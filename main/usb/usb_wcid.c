// WCID (MS OS 2.0) descriptor set — see usb_wcid.h for why this exists.
//
// Layout of the descriptor set below (Microsoft "MS OS 2.0 Descriptors" spec):
//   set header  →  { compatible ID "WINUSB", registry property
//                    DeviceInterfaceGUIDs }
// The registry property is what lets WinUSB apps find the device by GUID; the
// compatible ID is what makes Windows load WinUSB in the first place.
//
// The features sit DIRECTLY under the set header — device scope. Do NOT wrap
// them in a configuration subset + function subset (which is what TinyUSB's
// webusb_serial example does, and what this file used to do): a function subset
// scopes its compatible ID to a *function PDO*, and function PDOs only exist on
// COMPOSITE devices, where usbccgp creates them. This device is single-interface
// with bDeviceClass 0 and no IAD, so Windows never loads usbccgp, no function
// PDO is ever created, and a function-scoped compatible ID lands on nothing:
// MS_COMP_WINUSB never reaches the device node and the device sits at
// CM_PROB_FAILED_INSTALL (28) with no driver — while the descriptors themselves
// validate clean, which is what makes this so hard to see.

#include "usb_wcid.h"

#include "sdkconfig.h"

#if CONFIG_BRIDGE_USB_WCID

#include "proto/i2c_tiny_usb_proto.h"

// The host asks for the descriptor set with wIndex = 7.
#define WCID_MS_OS_20_DESC_INDEX 7

// A vendor code inside the protocol's bRequest range would shadow a CMD_*.
// Kconfig ranges this to 8..255; assert it here so a bad edit fails the build.
_Static_assert(CONFIG_BRIDGE_USB_WCID_VENDOR_CODE > (CMD_I2C_IO | CMD_I2C_IO_MASK),
               "WCID vendor code collides with the i2c-tiny-usb CMD_* range");

// --- MS OS 2.0 descriptor set ------------------------------------------------

// "DeviceInterfaceGUIDs" (UTF-16LE, NUL-terminated) = 42 bytes.
#define WCID_PROP_NAME                                                          \
    'D', 0, 'e', 0, 'v', 0, 'i', 0, 'c', 0, 'e', 0, 'I', 0, 'n', 0, 't', 0,     \
        'e', 0, 'r', 0, 'f', 0, 'a', 0, 'c', 0, 'e', 0, 'G', 0, 'U', 0, 'I', 0, \
        'D', 0, 's', 0, 0, 0
#define WCID_PROP_NAME_LEN 42

// Our device interface GUID (REG_MULTI_SZ: UTF-16LE, double-NUL) = 80 bytes.
// Arbitrary but stable — hosts key off it, so do not change it casually.
#define WCID_PROP_DATA                                                            \
    '{', 0, '1', 0, 'F', 0, 'C', 0, '1', 0, 'B', 0, '2', 0, '9', 0, 'D', 0, '-',  \
        0, '8', 0, 'E', 0, '5', 0, 'A', 0, '-', 0, '4', 0, 'A', 0, '1', 0, 'E',   \
        0, '-', 0, '9', 0, 'E', 0, '6', 0, '2', 0, '-', 0, '3', 0, 'B', 0, '0',   \
        0, 'C', 0, '5', 0, 'A', 0, '0', 0, 'D', 0, '7', 0, 'F', 0, '4', 0, '1',   \
        0, '}', 0, 0, 0, 0, 0
#define WCID_PROP_DATA_LEN 80

#define WCID_REG_PROPERTY_LEN (10 + WCID_PROP_NAME_LEN + WCID_PROP_DATA_LEN) // 132
#define WCID_COMPATIBLE_ID_LEN 20
#define WCID_DESC_SET_LEN (10 + WCID_COMPATIBLE_ID_LEN + WCID_REG_PROPERTY_LEN) // 162

static const uint8_t s_ms_os_20_desc[] = {
    // Set header
    U16_TO_U8S_LE(0x000A), U16_TO_U8S_LE(MS_OS_20_SET_HEADER_DESCRIPTOR),
    U32_TO_U8S_LE(0x06030000), // Windows 8.1 and later
    U16_TO_U8S_LE(WCID_DESC_SET_LEN),

    // Compatible ID: load WinUSB. Device scope — see the header comment.
    U16_TO_U8S_LE(WCID_COMPATIBLE_ID_LEN),
    U16_TO_U8S_LE(MS_OS_20_FEATURE_COMPATBLE_ID),
    'W', 'I', 'N', 'U', 'S', 'B', 0x00, 0x00, // CompatibleID
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // SubCompatibleID (none)

    // Registry property: DeviceInterfaceGUIDs = {our GUID}
    U16_TO_U8S_LE(WCID_REG_PROPERTY_LEN),
    U16_TO_U8S_LE(MS_OS_20_FEATURE_REG_PROPERTY),
    U16_TO_U8S_LE(0x0007), // REG_MULTI_SZ
    U16_TO_U8S_LE(WCID_PROP_NAME_LEN), WCID_PROP_NAME,
    U16_TO_U8S_LE(WCID_PROP_DATA_LEN), WCID_PROP_DATA,
};

_Static_assert(sizeof(s_ms_os_20_desc) == WCID_DESC_SET_LEN,
               "MS OS 2.0 descriptor set length disagrees with its header");

// --- BOS ----------------------------------------------------------------------

#define WCID_BOS_TOTAL_LEN (TUD_BOS_DESC_LEN + TUD_BOS_MICROSOFT_OS_DESC_LEN)

static const uint8_t s_bos_desc[] = {
    TUD_BOS_DESCRIPTOR(WCID_BOS_TOTAL_LEN, 1),
    TUD_BOS_MS_OS_20_DESCRIPTOR(WCID_DESC_SET_LEN,
                                CONFIG_BRIDGE_USB_WCID_VENDOR_CODE),
};

_Static_assert(sizeof(s_bos_desc) == WCID_BOS_TOTAL_LEN, "BOS length mismatch");

// TinyUSB declares this weak; defining it is what publishes the BOS descriptor.
uint8_t const *tud_descriptor_bos_cb(void)
{
    return s_bos_desc;
}

// --- control requests ------------------------------------------------------------

bool usb_wcid_claims(const tusb_control_request_t *request)
{
    return request->bRequest == CONFIG_BRIDGE_USB_WCID_VENDOR_CODE &&
           request->wIndex == WCID_MS_OS_20_DESC_INDEX;
}

bool usb_wcid_reply(uint8_t rhport, const tusb_control_request_t *request)
{
    return tud_control_xfer(rhport, (tusb_control_request_t *)request,
                            (void *)s_ms_os_20_desc, sizeof(s_ms_os_20_desc));
}

#else // !CONFIG_BRIDGE_USB_WCID

bool usb_wcid_claims(const tusb_control_request_t *request)
{
    (void)request;
    return false;
}

bool usb_wcid_reply(uint8_t rhport, const tusb_control_request_t *request)
{
    (void)rhport;
    (void)request;
    return false; // stall — never reached, usb_wcid_claims() said no
}

#endif // CONFIG_BRIDGE_USB_WCID
