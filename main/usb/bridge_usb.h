// USB side — TinyUSB device init and the i2c-tiny-usb EP0 service.
//
// All protocol traffic is vendor-type control transfers on EP0, handled in
// tud_vendor_control_xfer_cb (bridge_usb.c). No bulk traffic is used even
// though the vendor interface declares bulk endpoints (unclaimed-interface
// workaround — see docs/USB_PROTOCOL.md §구현 참고).

#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Install TinyUSB with the i2c-tiny-usb identity (usb_descriptors.c) and
// start servicing control transfers. bridge_i2c_init() must have succeeded.
esp_err_t bridge_usb_init(void);

#ifdef __cplusplus
}
#endif
