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

#include "sdkconfig.h"

#include "proto/i2c_tiny_usb_proto.h"

// 0x0201 makes the host fetch the BOS descriptor, which is where the MS OS 2.0
// platform capability lives (usb_wcid.c). Without WCID we stay at plain 2.00.
// The kernel driver binds by VID/PID and ignores this either way.
#if CONFIG_BRIDGE_USB_WCID
#define BRIDGE_BCD_USB 0x0201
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
    .bcdDevice          = 0x0200, // kernel driver only logs this ("version 2.00")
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

// Index 0 must be the 2-byte LANGID; esp_tinyusb converts the rest to UTF-16.
// The three names are Kconfig-settable: they are what `lsusb`/Device Manager
// show. Only VID/PID decide which driver binds, so renaming is cosmetic and
// safe — the kernel still claims the device as i2c-tiny-usb.
static const char *s_string_desc[] = {
    (const char[]){0x09, 0x04},          // 0: LANGID en-US
    CONFIG_BRIDGE_USB_MANUFACTURER,      // 1: iManufacturer
    CONFIG_BRIDGE_USB_PRODUCT,           // 2: iProduct
    CONFIG_BRIDGE_USB_SERIAL,            // 3: iSerialNumber
};

void usb_descriptors_apply(tinyusb_config_t *cfg)
{
    cfg->descriptor.device            = &s_device_desc;
    cfg->descriptor.qualifier         = NULL;
    cfg->descriptor.string            = s_string_desc;
    cfg->descriptor.string_count      = sizeof(s_string_desc) / sizeof(s_string_desc[0]);
    cfg->descriptor.full_speed_config = s_fs_config_desc;
    cfg->descriptor.high_speed_config = NULL; // ESP32-S3 USB-OTG is FS-only
}
