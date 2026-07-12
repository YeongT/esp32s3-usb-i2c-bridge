// Vendor extension: read back what the I2C engine actually saw.
//
// Why this exists: CMD_GET_STATUS is a single byte and the protocol only lets
// it say IDLE / ADDRESS_ACK / ADDRESS_NAK. Every failure — a real wire NAK, a
// driver-level ESP_ERR_INVALID_ARG, a timeout — collapses into ADDRESS_NAK, so
// from the host a dead bus and a rejected argument look identical. That makes
// bring-up failures undiagnosable without a serial console, and once TinyUSB
// owns the USB PHY there is no console (see usb_reboot.h).
//
// This command surfaces the facts that disambiguate them:
//   - the raw esp_err_t of the last i2c_master_* call, and which call it was
//   - the idle levels of the SDA/SCL pads
//   - the boot-time pin selftest, and whether the internal pull-ups are on
//
// The line levels alone are a trap: a pad with no pull-up floats and still reads
// HIGH, so "SDA/SCL both 1" is NOT evidence of a healthy bus. The selftest's
// pull-down bit and the internal-pull-up flag are what make the difference
// between a pulled-up bus that NAKs (a real answer from the slave) and a bus
// nothing is holding (ACK sampling on noise) visible from the host.
//
// OUR extension, not part of i2c-tiny-usb: the bRequest is kept outside the
// CMD_* range (0..7) and distinct from the WCID and reboot codes. The Linux
// kernel driver never sends it; only tools/bridge_debug.py does.
//
// Compiled to nothing when CONFIG_BRIDGE_USB_DEBUG_CMD is off.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "tusb.h"

#ifdef __cplusplus
extern "C" {
#endif

// Reply payload, little-endian. Keep in sync with tools/bridge_debug.py.
#define USB_DEBUG_REPLY_LEN 11

// Byte 10 flags.
#define USB_DEBUG_FLAG_INTERNAL_PULLUP (1u << 0)

// True if this vendor request is the debug-readback command.
bool usb_debug_claims(const tusb_control_request_t *request);

// Answer with USB_DEBUG_REPLY_LEN bytes:
//   [0..3] int32  raw esp_err_t of the last i2c_master_* call
//   [4]    uint8  which call it was (i2c_bus_op_t)
//   [5]    uint8  SDA pad level (0/1)
//   [6]    uint8  SCL pad level (0/1)
//   [7]    uint8  current STATUS_* byte
//   [8]    uint8  SDA boot-time pin selftest bits (i2c_bus_selftest)
//   [9]    uint8  SCL boot-time pin selftest bits
//   [10]   uint8  build flags (USB_DEBUG_FLAG_*)
bool usb_debug_reply(uint8_t rhport, const tusb_control_request_t *request);

#ifdef __cplusplus
}
#endif
