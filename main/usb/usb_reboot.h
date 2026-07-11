// Vendor extension: reboot into the ROM serial download mode.
//
// Why this exists: once TinyUSB claims the USB-OTG PHY, USB-Serial-JTAG is gone
// and the board no longer offers a COM port. Reflashing then needs the BOOT +
// RESET button dance — impossible on a board whose buttons are unreachable
// (enclosed, soldered down, remote). This command lets the host ask the chip to
// reboot itself into download mode, so a flash is one command away.
//
// This is OUR extension, not part of the i2c-tiny-usb protocol — hence its own
// file and a bRequest kept far away from both the CMD_* range (0..7) and the
// WCID vendor code. The Linux kernel driver never sends it; only our tools do
// (tools/bridge_reboot.py).
//
// Compiled to nothing when CONFIG_BRIDGE_USB_REBOOT_CMD is off. Leave it off if
// an untrusted host must never be able to knock the device offline.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "tusb.h"

#ifdef __cplusplus
extern "C" {
#endif

// True if this vendor request is the reboot-to-download command.
bool usb_reboot_claims(const tusb_control_request_t *request);

// ACK the request, then reboot into download mode shortly after (the delay lets
// the USB status stage complete, so the host sees success rather than a stall).
bool usb_reboot_reply(uint8_t rhport, const tusb_control_request_t *request);

#ifdef __cplusplus
}
#endif
