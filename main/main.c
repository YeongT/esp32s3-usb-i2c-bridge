// esp32s3-usb-i2c-bridge — application entry point.
//
// Boot flow (docs/SPEC_BRIDGE.md §4):
//   I2C master init → USB (TinyUSB vendor) init → EP0 service runs in the
//   TinyUSB task; app_main has nothing left to do.

#include "esp_log.h"
#include "sdkconfig.h"

#include "i2c/bridge_i2c.h"
#include "usb/bridge_usb.h"

static const char *TAG = "bridge";

void app_main(void)
{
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
