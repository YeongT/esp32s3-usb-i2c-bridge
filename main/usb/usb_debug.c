// I2C debug readback vendor command — see usb_debug.h for why.

#include "usb_debug.h"

#include "sdkconfig.h"

#if CONFIG_BRIDGE_USB_DEBUG_CMD

#include "i2c/bridge_i2c.h"
#include "i2c/i2c_bus.h"
#include "proto/i2c_tiny_usb_proto.h"

// Same collision rules as the reboot command: must clear the CMD_* range and
// not shadow the other vendor codes. Kconfig ranges it to 8..255; these asserts
// catch the ways a bad value could still slip through.
_Static_assert(CONFIG_BRIDGE_USB_DEBUG_CMD_CODE > (CMD_I2C_IO | CMD_I2C_IO_MASK),
               "debug vendor code collides with the i2c-tiny-usb CMD_* range");
#if CONFIG_BRIDGE_USB_WCID
_Static_assert(CONFIG_BRIDGE_USB_DEBUG_CMD_CODE != CONFIG_BRIDGE_USB_WCID_VENDOR_CODE,
               "debug vendor code collides with the WCID vendor code");
#endif
#if CONFIG_BRIDGE_USB_REBOOT_CMD
_Static_assert(CONFIG_BRIDGE_USB_DEBUG_CMD_CODE != CONFIG_BRIDGE_USB_REBOOT_CMD_CODE,
               "debug vendor code collides with the reboot vendor code");
#endif

static uint8_t s_reply[USB_DEBUG_REPLY_LEN];

bool usb_debug_claims(const tusb_control_request_t *request)
{
    return request->bRequest == CONFIG_BRIDGE_USB_DEBUG_CMD_CODE;
}

bool usb_debug_reply(uint8_t rhport, const tusb_control_request_t *request)
{
    i2c_bus_op_t op = I2C_BUS_OP_NONE;
    const int32_t err = (int32_t)i2c_bus_last_error(&op);

    s_reply[0] = (uint8_t)(err & 0xFF); // __le32
    s_reply[1] = (uint8_t)((err >> 8) & 0xFF);
    s_reply[2] = (uint8_t)((err >> 16) & 0xFF);
    s_reply[3] = (uint8_t)((err >> 24) & 0xFF);
    s_reply[4] = (uint8_t)op;
    i2c_bus_line_levels(&s_reply[5], &s_reply[6]);
    s_reply[7] = bridge_i2c_status();
    i2c_bus_selftest(&s_reply[8], &s_reply[9]);
    s_reply[10] = i2c_bus_internal_pullup() ? USB_DEBUG_FLAG_INTERNAL_PULLUP : 0;

    return tud_control_xfer(rhport, (tusb_control_request_t *)request,
                            s_reply, sizeof(s_reply));
}

#else // !CONFIG_BRIDGE_USB_DEBUG_CMD

bool usb_debug_claims(const tusb_control_request_t *request)
{
    (void)request;
    return false;
}

bool usb_debug_reply(uint8_t rhport, const tusb_control_request_t *request)
{
    (void)rhport;
    (void)request;
    return false; // unreachable — usb_debug_claims() said no
}

#endif // CONFIG_BRIDGE_USB_DEBUG_CMD
