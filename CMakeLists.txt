# ESP-IDF project entry point.
# Requires IDF_PATH in the environment (source $IDF_PATH/export.sh first).
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

project(esp32s3-usb-i2c-bridge)
