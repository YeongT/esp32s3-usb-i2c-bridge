// esp32s3-usb-i2c-bridge — application entry point.
//
// BOOTSTRAP ONLY. This is a scaffold so the project configures and builds.
// The USB device (i2c-tiny-usb emulation) and the I2C master driver are NOT
// implemented here yet — see docs/ for the contract they must satisfy.

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bridge";

void app_main(void)
{
    ESP_LOGI(TAG, "esp32s3-usb-i2c-bridge bootstrap: no driver wired yet");

    // Driver init goes here once implemented:
    //   1. TinyUSB vendor device init (i2c-tiny-usb emulation)
    //   2. I2C master init (GPIO, clock)
    //   3. control-transfer service loop
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
