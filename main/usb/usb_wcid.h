// WCID (Windows Compatible ID) — MS OS 2.0 descriptors.
//
// Purely a host-side convenience for Windows: it makes Windows bind WinUSB to
// this device automatically, so libusb/pyusb hosts work without Zadig. Linux is
// unaffected — the kernel binds i2c-tiny-usb by VID/PID and never asks for
// these descriptors.
//
// Two pieces are needed, and both are wired here:
//   1. A BOS descriptor advertising the MS OS 2.0 platform capability. The host
//      only asks for BOS if bcdUSB >= 0x0201 (see usb_descriptors.c).
//   2. A vendor control request (bRequest = BRIDGE_USB_WCID_VENDOR_CODE,
//      wIndex = 7) returning the MS OS 2.0 descriptor set. The vendor code must
//      stay outside the CMD_* range (0..7) or it would shadow the protocol —
//      Kconfig enforces the range, and a static assert backs it up.
//
// Compiled to nothing when CONFIG_BRIDGE_USB_WCID is off.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "tusb.h"

#ifdef __cplusplus
extern "C" {
#endif

// True if this vendor control request is the host asking for the MS OS 2.0
// descriptor set (rather than an i2c-tiny-usb protocol command).
bool usb_wcid_claims(const tusb_control_request_t *request);

// Answer a request that usb_wcid_claims() accepted. Returns false to stall.
bool usb_wcid_reply(uint8_t rhport, const tusb_control_request_t *request);

#ifdef __cplusplus
}
#endif
