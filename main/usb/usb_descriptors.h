// USB descriptors for the i2c-tiny-usb identity.
//
// Kept separate from bridge_usb.c so the enumeration identity (what the
// Linux kernel driver binds to) is reviewable in one place.

#pragma once

#include "tinyusb.h"

#ifdef __cplusplus
extern "C" {
#endif

// Fill the descriptor part of an esp_tinyusb config with the i2c-tiny-usb
// identity (VID/PID from i2c_tiny_usb_proto.h, one 0-endpoint vendor
// interface, EN-US strings).
void usb_descriptors_apply(tinyusb_config_t *cfg);

#ifdef __cplusplus
}
#endif
