// USB side — i2c-tiny-usb EP0 service on TinyUSB (esp_tinyusb 2.x).
//
// All protocol commands arrive as vendor-TYPE control requests. TinyUSB
// routes those to tud_vendor_control_xfer_cb BEFORE its recipient-based
// interface dispatch (usbd.c process_control_request), which matters because
// the kernel driver abuses wIndex as the I2C slave address while claiming
// USB_RECIP_INTERFACE.
//
// Protocol contract this file must uphold (docs/USB_PROTOCOL.md):
//  - CMD_SET_DELAY must ACK, or kernel probe() fails with -EIO.
//  - A NAKed read must still complete the IN data stage with wLength bytes
//    (zeros); the NAK is reported via CMD_GET_STATUS → host gets -ENXIO.
//    Stalling instead corrupts the errno to -EIO (known clone bug).
//  - Kernel reads CMD_GET_STATUS after every CMD_I2C_IO message.

#include "bridge_usb.h"

#include "esp_log.h"
#include "sdkconfig.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"

#include "i2c/bridge_i2c.h"
#include "proto/i2c_tiny_usb_proto.h"
#include "usb/usb_debug.h"
#include "usb/usb_descriptors.h"
#include "usb/usb_reboot.h"
#include "usb/usb_wcid.h"

static const char *TAG = "bridge_usb";

// EP0 staging buffer. usbd_control moves it in 64B chunks; the pointer is
// held across the async data stage, so it must be static.
static uint8_t s_xfer_buf[I2C_TINY_USB_MAX_MSG_LEN + 1];

// Host attach/detach/suspend: drop any half-staged segment so the next
// session starts clean (SPEC §4 핫플러그). esp_tinyusb owns the raw
// tud_mount/umount/suspend callbacks and forwards them as events.
static void on_usb_event(tinyusb_event_t *event, void *arg)
{
    (void)arg;
    switch (event->id) {
    case TINYUSB_EVENT_ATTACHED:
        ESP_LOGI(TAG, "usb attached");
        bridge_i2c_abort();
        break;
    case TINYUSB_EVENT_DETACHED:
        ESP_LOGI(TAG, "usb detached");
        bridge_i2c_abort();
        break;
#ifdef CONFIG_TINYUSB_SUSPEND_CALLBACK
    case TINYUSB_EVENT_SUSPENDED:
        bridge_i2c_abort();
        break;
#endif
    default:
        break;
    }
}

esp_err_t bridge_usb_init(void)
{
    tinyusb_config_t cfg = TINYUSB_DEFAULT_CONFIG();
    usb_descriptors_apply(&cfg);
    cfg.event_cb = on_usb_event;
    cfg.event_arg = NULL;
    return tinyusb_driver_install(&cfg);
}

// --- simple commands ---------------------------------------------------------

static bool handle_echo(uint8_t rhport, tusb_control_request_t const *request)
{
    s_xfer_buf[0] = (uint8_t)(request->wValue & 0xFF);
    s_xfer_buf[1] = (uint8_t)(request->wValue >> 8);
    return tud_control_xfer(rhport, (tusb_control_request_t *)request,
                            s_xfer_buf, 2);
}

static bool handle_get_func(uint8_t rhport, tusb_control_request_t const *request)
{
    const uint32_t func = PROTO_GET_FUNC_REPLY;
    s_xfer_buf[0] = (uint8_t)(func & 0xFF); // __le32
    s_xfer_buf[1] = (uint8_t)((func >> 8) & 0xFF);
    s_xfer_buf[2] = (uint8_t)((func >> 16) & 0xFF);
    s_xfer_buf[3] = (uint8_t)((func >> 24) & 0xFF);
    return tud_control_xfer(rhport, (tusb_control_request_t *)request,
                            s_xfer_buf, 4);
}

static bool handle_get_status(uint8_t rhport, tusb_control_request_t const *request)
{
    s_xfer_buf[0] = bridge_i2c_status();
    return tud_control_xfer(rhport, (tusb_control_request_t *)request,
                            s_xfer_buf, 1);
}

static bool handle_set_delay(uint8_t rhport, tusb_control_request_t const *request)
{
    // wValue = bit delay in us (kernel module param, default 10).
    // Reference-firmware semantics: SCL period ≈ wValue us → 1e6/wValue Hz.
#if CONFIG_BRIDGE_HONOR_SET_DELAY
    if (request->wValue > 0) {
        bridge_i2c_set_clock(1000000u / request->wValue);
    }
#else
    ESP_LOGI(TAG, "set_delay %u ignored (Kconfig)", request->wValue);
#endif
    // MUST ACK regardless — kernel probe() fails on stall.
    return tud_control_status(rhport, (tusb_control_request_t *)request);
}

// --- CMD_I2C_IO ---------------------------------------------------------------

static bool handle_i2c_io_setup(uint8_t rhport,
                                tusb_control_request_t const *request)
{
    const bool begin = request->bRequest & CMD_I2C_IO_BEGIN;
    const bool end = request->bRequest & CMD_I2C_IO_END;
    const bool is_read = request->wValue & PROTO_I2C_M_RD;
    const uint8_t addr = (uint8_t)(request->wIndex & 0x7F);
    const uint16_t len = request->wLength;

    if (len > I2C_TINY_USB_MAX_MSG_LEN) {
        // Out of contract (reference cap). Stall → host sees -EIO.
        ESP_LOGW(TAG, "msg len %u > %u, stalling", len, I2C_TINY_USB_MAX_MSG_LEN);
        return false;
    }

    // Direction sanity: I2C_M_RD must ride an IN request and vice versa.
    const bool usb_in = (request->bmRequestType_bit.direction == TUSB_DIR_IN);
    if (usb_in != is_read) {
        ESP_LOGW(TAG, "direction mismatch (usb_in=%d rd=%d), stalling",
                 usb_in, is_read);
        return false;
    }

    if (is_read) {
        // Execute now, answer with data. Zero-filled on NAK — never stall,
        // never short: status carries the verdict.
        bridge_i2c_read(addr, s_xfer_buf, len, begin, end);
        if (len == 0) {
            return tud_control_status(rhport, (tusb_control_request_t *)request);
        }
        return tud_control_xfer(rhport, (tusb_control_request_t *)request,
                                s_xfer_buf, len);
    }

    if (len == 0) {
        // SMBus-quick probe (i2cdetect default scan) — execute immediately,
        // there is no data stage.
        bridge_i2c_write(addr, NULL, 0, begin, end);
        return tud_control_status(rhport, (tusb_control_request_t *)request);
    }

    // Write with payload: receive the data stage into the buffer first;
    // execution happens at CONTROL_STAGE_DATA.
    return tud_control_xfer(rhport, (tusb_control_request_t *)request,
                            s_xfer_buf, len);
}

static bool handle_i2c_io_data(tusb_control_request_t const *request)
{
    const bool is_read = request->wValue & PROTO_I2C_M_RD;
    if (is_read || request->wLength == 0) {
        return true; // IN data already sent / nothing to execute
    }

    const bool begin = request->bRequest & CMD_I2C_IO_BEGIN;
    const bool end = request->bRequest & CMD_I2C_IO_END;
    const uint8_t addr = (uint8_t)(request->wIndex & 0x7F);

    // Execute the write now that the payload landed. Always complete the
    // status stage — a NAK is reported via CMD_GET_STATUS, not a stall.
    bridge_i2c_write(addr, s_xfer_buf, request->wLength, begin, end);
    return true;
}

// --- TinyUSB callbacks ----------------------------------------------------------

bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage,
                                tusb_control_request_t const *request)
{
    const uint8_t breq = request->bRequest;
    const bool is_i2c_io = (breq & ~CMD_I2C_IO_MASK) == CMD_I2C_IO;

    if (stage == CONTROL_STAGE_SETUP) {
        // Windows asks for the MS OS 2.0 descriptor set with a vendor code kept
        // outside the CMD_* range, so this can never shadow the protocol.
        if (usb_wcid_claims(request)) {
            return usb_wcid_reply(rhport, request);
        }
        // Our own extensions, likewise coded outside the CMD_* range.
        if (usb_reboot_claims(request)) {
            return usb_reboot_reply(rhport, request);
        }
        if (usb_debug_claims(request)) {
            return usb_debug_reply(rhport, request);
        }
        if (is_i2c_io) {
            return handle_i2c_io_setup(rhport, request);
        }
        switch (breq) {
        case CMD_ECHO:
            return handle_echo(rhport, request);
        case CMD_GET_FUNC:
            return handle_get_func(rhport, request);
        case CMD_SET_DELAY:
            return handle_set_delay(rhport, request);
        case CMD_GET_STATUS:
            return handle_get_status(rhport, request);
        default:
            ESP_LOGW(TAG, "unknown bRequest 0x%02x", breq);
            return false; // stall
        }
    }

    if (stage == CONTROL_STAGE_DATA && is_i2c_io) {
        return handle_i2c_io_data(request);
    }

    return true; // ACK stage / nothing to do
}

