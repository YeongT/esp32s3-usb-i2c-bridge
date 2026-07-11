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

Bootstrap scaffold. Project builds; the USB device and I2C master driver are
**not implemented yet**. See [`docs/`](docs/) for the contract they must meet.

## Build

```bash
. $IDF_PATH/export.sh          # ESP-IDF v5.x
idf.py set-target esp32s3       # target is also pinned in sdkconfig.defaults
idf.py build
idf.py -p <PORT> flash monitor
```

## Docs

- [`docs/README.md`](docs/README.md) — spec index
- [`docs/SPEC_BRIDGE.md`](docs/SPEC_BRIDGE.md) — architecture, hardware, scope, acceptance
- [`docs/USB_PROTOCOL.md`](docs/USB_PROTOCOL.md) — i2c-tiny-usb emulation contract
