// USB descriptors — i2c-tiny-usb identity.
//
// The Linux kernel driver (drivers/i2c/busses/i2c-tiny-usb.c) binds by
// VID/PID only and talks exclusively over EP0 vendor control transfers, so
// the configuration is a single vendor-class interface with ZERO endpoints —
// the same layout as the original AVR firmware. TinyUSB v0.19 vendord_open()
// claims such an interface cleanly (verified; do not pair with TinyUSB <0.19).
//
// Kernel-side constraint: the vendor interface must NOT sit inside an
// Interface Association whose bFunctionClass != 0xFF, or probe() returns
// -ENODEV. No IAD here at all.

#include "usb_descriptors.h"

#include <stdio.h>

#include "esp_mac.h"
#include "sdkconfig.h"

#include "proto/i2c_tiny_usb_proto.h"

// A BOS descriptor — where the MS OS 2.0 platform capability lives (usb_wcid.c)
// — is only fetched by the host if bcdUSB says the device speaks USB 2.1. The
// USB 2.1 ECN puts the floor at 0x0201; we report 0x0210, which is what the
// field-proven MS OS 2.0 implementations report (TinyUSB's own webusb_serial
// example, Zephyr). 0x0201 was never shown to be the problem — WinUSB binding
// was broken by the compatible-ID scope in usb_wcid.c, and that is what fixed
// it — so treat 0x0210 as "match what is known to work", not as a fix.
// Without WCID we stay at plain 2.00. The kernel driver binds by VID/PID and
// ignores this either way.
#if CONFIG_BRIDGE_USB_WCID
#define BRIDGE_BCD_USB 0x0210
#else
#define BRIDGE_BCD_USB 0x0200
#endif

static const tusb_desc_device_t s_device_desc = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = BRIDGE_BCD_USB,
    .bDeviceClass       = 0x00, // class at interface level
    .bDeviceSubClass    = 0x00,
    .bDeviceProtocol    = 0x00,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE, // 64, fixed by esp_tinyusb
    .idVendor           = I2C_TINY_USB_VID,
    .idProduct          = I2C_TINY_USB_PID,
    // Descriptor revision, bumped from 0x0200 when the MS OS 2.0 set was fixed.
    // Windows keys some per-device caches (usbflags) on VID/PID/bcdDevice, so a
    // host that met an older, WCID-broken build of this firmware would otherwise
    // keep answering from that cache. Belt-and-braces only: the device node —
    // where the driver verdict actually lives — is keyed on the serial, which is
    // now per-chip (see serial_string below). The kernel driver only logs this
    // ("version 2.01"), so it is free on Linux.
    .bcdDevice          = 0x0201,
    .iManufacturer      = 0x01,
    .iProduct           = 0x02,
    .iSerialNumber      = 0x03,
    .bNumConfigurations = 0x01,
};

// One vendor-class interface, bNumEndpoints = 0: all traffic is EP0.
#define ITF_I2C_DESC_LEN 9
#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + ITF_I2C_DESC_LEN)

static const uint8_t s_fs_config_desc[] = {
    // config number, interface count, string index, total length, attributes, power (mA)
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, CONFIG_TOTAL_LEN, 0, 100),
    // bLength, bDescriptorType, bInterfaceNumber, bAlternateSetting,
    // bNumEndpoints, bInterfaceClass, bInterfaceSubClass, bInterfaceProtocol, iInterface
    ITF_I2C_DESC_LEN, TUSB_DESC_INTERFACE, 0x00, 0x00, 0x00,
    TUSB_CLASS_VENDOR_SPECIFIC, 0x00, 0x00, 0x00,
};

// iSerialNumber. A USB serial is supposed to be unique per UNIT, and a string
// baked into Kconfig is identical on every board running this firmware. That is
// not cosmetic: Windows keys its device node — and the driver-match verdict and
// displayed name cached on that node — on VID/PID/serial, so two such boards
// collide on one host, and udev cannot pin them to stable /dev/i2c-* symlinks
// either. So default to the chip's eFuse MAC: unique per chip, stable across
// reflash. An explicit CONFIG_BRIDGE_USB_SERIAL still wins, for pinning one
// known board to a known string.
static char s_serial[13]; // 12 hex digits + NUL

static const char *serial_string(void)
{
    if (CONFIG_BRIDGE_USB_SERIAL[0] != '\0') {
        return CONFIG_BRIDGE_USB_SERIAL;
    }

    uint8_t mac[6] = {0};
    const esp_err_t err = esp_efuse_mac_get_default(mac);
    if (err != ESP_OK) {
        // No serial at all is legal (iSerialNumber = 0), but the host loses its
        // only stable per-unit key. Fall back to a fixed string and let the
        // collision be visible rather than silently dropping the descriptor.
        return "000000000000";
    }

    snprintf(s_serial, sizeof(s_serial), "%02X%02X%02X%02X%02X%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return s_serial;
}

// Index 0 must be the 2-byte LANGID; esp_tinyusb converts the rest to UTF-16.
// The names are Kconfig-settable: they are what `lsusb`/Device Manager show.
// Only VID/PID decide which driver binds, so renaming is cosmetic and safe —
// the kernel still claims the device as i2c-tiny-usb.
static const char *s_string_desc[] = {
    (const char[]){0x09, 0x04},          // 0: LANGID en-US
    CONFIG_BRIDGE_USB_MANUFACTURER,      // 1: iManufacturer
    CONFIG_BRIDGE_USB_PRODUCT,           // 2: iProduct
    NULL,                                // 3: iSerialNumber — set below
};

void usb_descriptors_apply(tinyusb_config_t *cfg)
{
    s_string_desc[3] = serial_string();

    cfg->descriptor.device            = &s_device_desc;
    cfg->descriptor.qualifier         = NULL;
    cfg->descriptor.string            = s_string_desc;
    cfg->descriptor.string_count      = sizeof(s_string_desc) / sizeof(s_string_desc[0]);
    cfg->descriptor.full_speed_config = s_fs_config_desc;
    cfg->descriptor.high_speed_config = NULL; // ESP32-S3 USB-OTG is FS-only
}
