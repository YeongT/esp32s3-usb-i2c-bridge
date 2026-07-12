# ESP-IDF project entry point.
# Requires IDF_PATH in the environment (source $IDF_PATH/export.sh first).
cmake_minimum_required(VERSION 3.16)

# Build only `main` and what it actually pulls in (plus IDF's common
# requirements). Without this, IDF compiles every component in the tree —
# esp_lcd, wifi_provisioning, lwip — none of which this firmware links.
set(COMPONENTS main)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

project(esp32s3-usb-i2c-bridge)
