// esp32s3-usb-i2c-bridge — application entry point.
//
// Boot flow (docs/SPEC_BRIDGE.md §4):
//   I2C master init → USB (TinyUSB vendor) init → EP0 service runs in the
//   TinyUSB task; app_main has nothing left to do.

#include "esp_log.h"
#include "sdkconfig.h"
#include "soc/rtc_cntl_reg.h"

#include "i2c/bridge_i2c.h"
#include "usb/bridge_usb.h"

static const char *TAG = "bridge";

// FORCE_DOWNLOAD_BOOT is a latch in the RTC domain: it survives a CPU reset, so
// whoever sets it (usb_reboot.c, or esptool when it drives the chip into the
// bootloader over USB-Serial-JTAG) leaves the board booting into ROM download
// mode *every* time until power is physically removed. Reaching app_main proves
// the download boot already happened and is done with, so clear the latch here —
// one successful boot now heals the board instead of wedging it.
static void clear_download_boot_latch(void)
{
    REG_CLR_BIT(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
}

void app_main(void)
{
    clear_download_boot_latch();

    esp_err_t err = bridge_i2c_init();
    if (err != ESP_OK) {
        // No bus, no bridge. Halt loudly instead of enumerating a device
        // that would silently fail every transaction (SPEC R4).
        ESP_LOGE(TAG, "i2c init failed: %s", esp_err_to_name(err));
        return;
    }

    err = bridge_usb_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "usb init failed: %s", esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "usb-i2c bridge up: sda=%d scl=%d clk=%dHz",
             CONFIG_BRIDGE_I2C_SDA_GPIO, CONFIG_BRIDGE_I2C_SCL_GPIO,
             CONFIG_BRIDGE_I2C_CLK_HZ);
}
