// i2c-tiny-usb segment model — see bridge_i2c.h.
//
// This layer owns the protocol semantics only. Every actual transfer goes
// through i2c_bus.h, which owns the IDF driver and its quirks (handle cache,
// mandatory post-failure bus reset, raw error bookkeeping).
//
// Status mapping: ESP_OK → STATUS_ADDRESS_ACK, everything else →
// STATUS_ADDRESS_NAK. The protocol has no third answer, so a wire NAK, a
// timeout and a driver rejection all collapse into one byte — which is exactly
// why the raw esp_err_t stays readable via CONFIG_BRIDGE_USB_DEBUG_CMD.

#include "bridge_i2c.h"

#include <string.h>

#include "esp_log.h"

#include "i2c/i2c_bus.h"
#include "proto/i2c_tiny_usb_proto.h"

static const char *TAG = "bridge_i2c";

// The deferred buffer holds AT MOST ONE no-STOP write segment (the write half
// of a write-then-read). Merging multiple segments is deliberately unsupported:
// the reference firmware issues repeated START + re-address for EVERY message,
// which the transaction-atomic IDF driver cannot reproduce — silently
// concatenating would alter wire semantics.
#define PENDING_BUF_LEN I2C_TINY_USB_MAX_MSG_LEN

static uint8_t s_status = STATUS_IDLE;

// Deferred (no-STOP) write segment — at most one (see PENDING_BUF_LEN note).
static uint8_t s_pend_buf[PENDING_BUF_LEN];
static uint16_t s_pend_len;
static bool s_pend_valid;
static uint8_t s_pend_addr;

esp_err_t bridge_i2c_init(void)
{
    return i2c_bus_init();
}

uint8_t bridge_i2c_status(void)
{
    return s_status;
}

void bridge_i2c_set_clock(uint32_t hz)
{
    i2c_bus_set_clock(hz);
}

static void pend_clear(void)
{
    s_pend_valid = false;
    s_pend_len = 0;
}

void bridge_i2c_abort(void)
{
    pend_clear();
    s_status = STATUS_IDLE;
}

static bool latch(esp_err_t err)
{
    s_status = (err == ESP_OK) ? STATUS_ADDRESS_ACK : STATUS_ADDRESS_NAK;
    return err == ESP_OK;
}

// Reject a message sequence the transaction-atomic IDF driver cannot put on the
// wire faithfully. An honest NAK beats silently altered semantics (SPEC R4).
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
        // Stage the write half of a write-then-read. Exactly one segment: a
        // second no-STOP write would need Sr + re-address on execution, which
        // transmit_receive cannot express.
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

        // Nothing touched the wire yet: report ACK optimistically. A real NAK
        // surfaces on the closing segment, which the kernel also status-checks
        // — same errno for the whole transfer.
        s_status = STATUS_ADDRESS_ACK;
        return true;
    }

    if (s_pend_valid) {
        // write+write: the reference firmware issues Sr + re-address between
        // messages; concatenating into one addressed write would corrupt
        // register-pointer devices. Not expressible — NAK.
        return reject_unsupported("write+write without STOP");
    }

    if (len == 0) {
        return latch(i2c_bus_probe(addr)); // SMBus quick (i2cdetect scan)
    }
    return latch(i2c_bus_write(addr, data, len));
}

bool bridge_i2c_read(uint8_t addr, uint8_t *data, uint16_t len,
                     bool begin, bool end)
{
    if (begin && s_pend_valid) {
        // A read carrying BEGIN starts a NEW kernel transaction — any pending
        // segment is stale leftover from an aborted transfer. Merging it would
        // silently clobber the slave's register pointer.
        pend_clear();
    }

    if (len == 0) {
        // The kernel never sends this (I2C_AQ_NO_ZERO_LEN_READ quirk); raw
        // hosts might. Closest bus semantic is a probe.
        pend_clear();
        return latch(i2c_bus_probe(addr));
    }

    memset(data, 0, len); // a NAKed read must still return wLength bytes

    if (!end) {
        // A read that leaves the bus open cannot be expressed with the
        // transaction-atomic IDF driver, and no known host generates it.
        return reject_unsupported("read without STOP");
    }

    if (s_pend_valid && s_pend_addr != addr) {
        return reject_unsupported("address change without STOP");
    }

    esp_err_t err;
    if (s_pend_valid) {
        // Deferred write + this read = one write-then-read with repeated START.
        err = i2c_bus_write_read(addr, s_pend_buf, s_pend_len, data, len);
        pend_clear();
    } else {
        err = i2c_bus_read(addr, data, len);
    }

    if (!latch(err)) {
        memset(data, 0, len);
        return false;
    }
    return true;
}
