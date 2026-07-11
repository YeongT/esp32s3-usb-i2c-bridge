# esp32s3-usb-i2c-bridge

ESP-IDF firmware for the **ESP32-S3** that exposes its native USB as a standard
Linux I2C adapter (`/dev/i2c-N`). A host that has no I2C pins (e.g. a laptop) can
then drive any I2C slave through this bridge with unmodified I2C code.

The device emulates the in-kernel **`i2c-tiny-usb`** protocol, so the host binds
it with no driver install.

> Scope: this repo is a **pure USB↔I2C bridge**. It is sensor-agnostic — it
> relays raw I2C transactions only. Register maps, power sequences, and value
> conversion belong to host-side driver code, not here.

## Status

Implemented, **not yet validated on hardware** (acceptance: docs/SPEC_BRIDGE.md §8).
Requires ESP-IDF **v5.2+** (new `driver/i2c_master.h`) and esp_tinyusb **2.x**
(TinyUSB ≥0.19 — older cores reject the 0-endpoint vendor interface).

## Build

```bash
. $IDF_PATH/export.sh          # ESP-IDF v5.2+
idf.py set-target esp32s3       # target is also pinned in sdkconfig.defaults
idf.py build
idf.py -p <PORT> flash monitor
```

Pins default to SDA=GPIO1 / SCL=GPIO2 (safe on ESP32-S3-CAM boards — clear of
camera data pins, straps, USB 19/20, LED 48). Change via
`idf.py menuconfig` → *USB-I2C Bridge*.

## Quick host check (Linux)

```bash
i2cdetect -l               # bridge listed as an i2c adapter
i2cdetect -y <N>           # slave addresses appear
i2cget -y <N> 0x68 0x00    # read a known register
```

## Docs

- [`docs/README.md`](docs/README.md) — spec index
- [`docs/SPEC_BRIDGE.md`](docs/SPEC_BRIDGE.md) — architecture, hardware, scope, acceptance
- [`docs/USB_PROTOCOL.md`](docs/USB_PROTOCOL.md) — i2c-tiny-usb emulation contract
