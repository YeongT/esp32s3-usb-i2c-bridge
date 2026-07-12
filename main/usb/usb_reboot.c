// Reboot-to-download-mode vendor command — see usb_reboot.h for why.

#include "usb_reboot.h"

#include "sdkconfig.h"

#if CONFIG_BRIDGE_USB_REBOOT_CMD

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "soc/rtc_cntl_reg.h"

#include "proto/i2c_tiny_usb_proto.h"

static const char *TAG = "usb_reboot";

// Must clear both the CMD_* range (0..7) and the WCID vendor code, or it would
// shadow a protocol command / the MS OS 2.0 fetch. Kconfig ranges it to 8..255;
// these asserts catch the two ways a bad value could still slip through.
_Static_assert(CONFIG_BRIDGE_USB_REBOOT_CMD_CODE > (CMD_I2C_IO | CMD_I2C_IO_MASK),
               "reboot vendor code collides with the i2c-tiny-usb CMD_* range");
#if CONFIG_BRIDGE_USB_WCID
_Static_assert(CONFIG_BRIDGE_USB_REBOOT_CMD_CODE != CONFIG_BRIDGE_USB_WCID_VENDOR_CODE,
               "reboot vendor code collides with the WCID vendor code");
#endif

// Delay before the reset fires. Long enough for the EP0 status stage to reach
// the host (so the tool reports success, not a broken pipe), short enough that
// the port is back in download mode before the host looks for it.
#define REBOOT_DELAY_US 50000 // 50ms

static void reboot_to_download(void *arg)
{
    (void)arg;
    // Latched in the RTC domain, so it survives the CPU reset below: the ROM
    // bootloader reads it and enters serial download instead of booting the
    // app — exactly what holding BOOT across a reset does, minus the button.
    //
    // Set the bit, do not REG_WRITE the register: the rest of OPTION1 is not
    // ours to clobber. app_main clears this latch on the next successful boot,
    // otherwise the board would re-enter download mode forever (it outlives a
    // CPU reset — only removing power clears the RTC domain).
    REG_SET_BIT(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
    esp_restart();
}

bool usb_reboot_claims(const tusb_control_request_t *request)
{
    return request->bRequest == CONFIG_BRIDGE_USB_REBOOT_CMD_CODE;
}

bool usb_reboot_reply(uint8_t rhport, const tusb_control_request_t *request)
{
    ESP_LOGW(TAG, "host asked for download mode — rebooting");

    const esp_timer_create_args_t args = {
        .callback = reboot_to_download,
        .name = "reboot_dl",
    };
    esp_timer_handle_t timer;
    if (esp_timer_create(&args, &timer) != ESP_OK ||
        esp_timer_start_once(timer, REBOOT_DELAY_US) != ESP_OK) {
        return false; // stall — the host must not think it worked
    }

    return tud_control_status(rhport, (tusb_control_request_t *)request);
}

#else // !CONFIG_BRIDGE_USB_REBOOT_CMD

bool usb_reboot_claims(const tusb_control_request_t *request)
{
    (void)request;
    return false;
}

bool usb_reboot_reply(uint8_t rhport, const tusb_control_request_t *request)
{
    (void)rhport;
    (void)request;
    return false; // unreachable — usb_reboot_claims() said no
}

#endif // CONFIG_BRIDGE_USB_REBOOT_CMD
