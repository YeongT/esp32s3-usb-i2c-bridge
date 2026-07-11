// I2C engine — see bridge_i2c.h for the segment/deferral model.
//
// Error-code mapping (verified against esp_driver_i2c sources v5.2..v5.5
// and master — docs/USB_PROTOCOL.md §검증 기준):
//   ESP_OK                          → STATUS_ADDRESS_ACK
//   ESP_ERR_INVALID_STATE (v5.x NAK)
//   ESP_ERR_INVALID_RESPONSE (v6+ NAK)
//   anything else                   → STATUS_ADDRESS_NAK
//   ESP_ERR_TIMEOUT additionally triggers a bus reset (9-pulse clear).
// i2c_master_probe() is the only call that separates NAK
// (ESP_ERR_NOT_FOUND) from a stuck bus (ESP_ERR_TIMEOUT).

#include "bridge_i2c.h"

#include <string.h>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "sdkconfig.h"

#include "proto/i2c_tiny_usb_proto.h"

static const char *TAG = "bridge_i2c";

// The deferred buffer holds AT MOST ONE no-STOP write segment (the write
// half of a write-then-read). Merging multiple segments is deliberately
// unsupported: the reference firmware issues repeated START + re-address
// for EVERY message, which the transaction-atomic IDF driver cannot
// reproduce — silently concatenating would alter wire semantics.
#define PENDING_BUF_LEN I2C_TINY_USB_MAX_MSG_LEN

#define I2C_7BIT_ADDR_COUNT 128

typedef struct {
    i2c_master_dev_handle_t handle;
    uint32_t speed_hz;
} dev_cache_entry_t;

static i2c_master_bus_handle_t s_bus;
static dev_cache_entry_t s_devs[I2C_7BIT_ADDR_COUNT];
static uint32_t s_speed_hz = CONFIG_BRIDGE_I2C_CLK_HZ;
static uint8_t s_status = STATUS_IDLE;

// Deferred (no-STOP) write segment — at most one (see PENDING_BUF_LEN note).
static uint8_t s_pend_buf[PENDING_BUF_LEN];
static uint16_t s_pend_len;
static bool s_pend_valid;
static uint8_t s_pend_addr;

// Kconfig bools are absent from sdkconfig.h when disabled — usable in #ifdef
// only, not as a C rvalue.
#ifdef CONFIG_BRIDGE_I2C_INTERNAL_PULLUP
#define BRIDGE_INTERNAL_PULLUP true
#else
#define BRIDGE_INTERNAL_PULLUP false
#endif

esp_err_t bridge_i2c_init(void)
{
    const i2c_master_bus_config_t bus_cfg = {
        .i2c_port = -1, // auto-select
        .sda_io_num = CONFIG_BRIDGE_I2C_SDA_GPIO,
        .scl_io_num = CONFIG_BRIDGE_I2C_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = BRIDGE_INTERNAL_PULLUP,
    };
    return i2c_new_master_bus(&bus_cfg, &s_bus);
}

uint8_t bridge_i2c_status(void)
{
    return s_status;
}

void bridge_i2c_abort(void)
{
    s_pend_valid = false;
    s_pend_len = 0;
    s_status = STATUS_IDLE;
}

void bridge_i2c_set_clock(uint32_t hz)
{
    if (hz < 10000) {
        hz = 10000;
    } else if (hz > 400000) {
        hz = 400000;
    }
    if (hz != s_speed_hz) {
        ESP_LOGI(TAG, "scl clock -> %luHz", (unsigned long)hz);
        s_speed_hz = hz; // handles re-created lazily in dev_get()
    }
}

// Lazy per-address device handle cache. Entries are re-created when the
// clock changed since creation; never removed otherwise.
static i2c_master_dev_handle_t dev_get(uint8_t addr)
{
    dev_cache_entry_t *entry = &s_devs[addr];

    if (entry->handle != NULL && entry->speed_hz != s_speed_hz) {
        if (i2c_master_bus_rm_device(entry->handle) != ESP_OK) {
            // Serialized caller, no transaction in flight — should not happen.
            ESP_LOGW(TAG, "rm_device 0x%02x failed, keeping stale speed", addr);
            return entry->handle;
        }
        entry->handle = NULL;
    }

    if (entry->handle == NULL) {
        const i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = addr,
            .scl_speed_hz = s_speed_hz,
        };
        esp_err_t err = i2c_master_bus_add_device(s_bus, &dev_cfg, &entry->handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "add_device 0x%02x: %s", addr, esp_err_to_name(err));
            entry->handle = NULL;
            return NULL;
        }
        entry->speed_hz = s_speed_hz;
    }
    return entry->handle;
}

// Latch STATUS_* from a transfer result; kick bus recovery on wire timeout.
static bool latch_result(esp_err_t err)
{
    if (err == ESP_OK) {
        s_status = STATUS_ADDRESS_ACK;
        return true;
    }
    s_status = STATUS_ADDRESS_NAK;
    if (err == ESP_ERR_TIMEOUT) {
        ESP_LOGW(TAG, "bus timeout — resetting (check wiring/pull-ups)");
        i2c_master_bus_reset(s_bus);
    }
    return false;
}

// SMBus-quick probe: START + addr + ACK-check + STOP, no data bytes.
// The only IDF call that supports a zero-length transaction.
static bool do_probe(uint8_t addr)
{
    esp_err_t err = i2c_master_probe(s_bus, addr, CONFIG_BRIDGE_I2C_TIMEOUT_MS);
    if (err == ESP_ERR_NOT_FOUND) {
        s_status = STATUS_ADDRESS_NAK; // clean NAK, no recovery needed
        return false;
    }
    return latch_result(err);
}

static void pend_clear(void)
{
    s_pend_valid = false;
    s_pend_len = 0;
}

// Reject a message sequence the transaction-atomic IDF driver cannot put on
// the wire faithfully. Honest NAK beats silently altered semantics (SPEC R4).
static bool reject_unsupported(const char *why)
{
    ESP_LOGW(TAG, "unsupported: %s", why);
    pend_clear();
    s_status = STATUS_ADDRESS_NAK;
    return false;
}

bool bridge_i2c_write(uint8_t addr, const uint8_t *data, uint16_t len,
                      bool begin, bool end)
{
    if (begin && s_pend_valid) {
        // New transaction while one was half-staged (aborted host transfer).
        pend_clear();
    }

    if (!end) {
        // Stage the write half of a write-then-read. Exactly one segment:
        // a second no-STOP write would need Sr + re-address on execution,
        // which transmit/transmit_receive cannot express.
        if (s_pend_valid) {
            return reject_unsupported("multiple no-STOP write segments");
        }
        if (len == 0) {
            // Zero-length prefix (S aW Sr ...) is likewise inexpressible:
            // transmit_receive requires write_size > 0.
            return reject_unsupported("zero-length no-STOP write");
        }
        s_pend_valid = true;
        s_pend_addr = addr;
        s_pend_len = len;
        memcpy(s_pend_buf, data, len);

        // Nothing touched the wire yet: report ACK optimistically. A real
        // NAK surfaces on the closing segment, which the kernel also
        // status-checks — same errno for the whole transfer.
        s_status = STATUS_ADDRESS_ACK;
        return true;
    }

    if (s_pend_valid) {
        // write+write: reference firmware issues Sr + re-address between
        // messages; concatenating into one addressed write would corrupt
        // register-pointer devices. Not expressible — NAK.
        return reject_unsupported("write+write without STOP");
    }

    if (len == 0) {
        return do_probe(addr);
    }

    i2c_master_dev_handle_t dev = dev_get(addr);
    if (dev == NULL) {
        s_status = STATUS_ADDRESS_NAK;
        return false;
    }
    return latch_result(
        i2c_master_transmit(dev, data, len, CONFIG_BRIDGE_I2C_TIMEOUT_MS));
}

bool bridge_i2c_read(uint8_t addr, uint8_t *data, uint16_t len,
                     bool begin, bool end)
{
    if (begin && s_pend_valid) {
        // A read carrying BEGIN starts a NEW kernel transaction — any
        // pending segment is stale leftover from an aborted transfer.
        // Merging it would silently clobber the slave's register pointer.
        pend_clear();
    }

    if (len == 0) {
        // Kernel never sends this (I2C_AQ_NO_ZERO_LEN_READ quirk); raw hosts
        // might. Closest bus semantic is a probe.
        pend_clear();
        return do_probe(addr);
    }

    memset(data, 0, len); // NAK path must still return wLength bytes

    if (!end) {
        // A read that leaves the bus open cannot be expressed with the
        // transaction-atomic IDF driver, and no known host generates it.
        ESP_LOGW(TAG, "unsupported: read without STOP");
        pend_clear();
        s_status = STATUS_ADDRESS_NAK;
        return false;
    }

    if (s_pend_valid && s_pend_addr != addr) {
        ESP_LOGW(TAG, "unsupported: addr change 0x%02x->0x%02x without STOP",
                 s_pend_addr, addr);
        pend_clear();
        s_status = STATUS_ADDRESS_NAK;
        return false;
    }

    i2c_master_dev_handle_t dev = dev_get(addr);
    if (dev == NULL) {
        pend_clear();
        s_status = STATUS_ADDRESS_NAK;
        return false;
    }

    esp_err_t err;
    if (s_pend_valid) {
        // Deferred write + this read = one write-then-read with repeated
        // START (i2c_master_transmit_receive inserts Sr, no STOP between).
        err = i2c_master_transmit_receive(dev, s_pend_buf, s_pend_len,
                                          data, len,
                                          CONFIG_BRIDGE_I2C_TIMEOUT_MS);
        pend_clear();
    } else {
        err = i2c_master_receive(dev, data, len, CONFIG_BRIDGE_I2C_TIMEOUT_MS);
    }

    if (!latch_result(err)) {
        memset(data, 0, len);
        return false;
    }
    return true;
}
