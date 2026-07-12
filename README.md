# esp32s3-usb-i2c-bridge

ESP-IDF firmware for the **ESP32-S3** that exposes its native USB as a standard
Linux I2C adapter (`/dev/i2c-N`). A host that has no I2C pins (e.g. a laptop) can
then drive any I2C slave through this bridge with unmodified I2C code.

The device emulates the in-kernel **`i2c-tiny-usb`** protocol, so the host binds
it with no driver install. On Windows it advertises WinUSB through MS OS 2.0
descriptors, so `tools/` runs there too — no Zadig, no manual driver bind.

> Scope: this repo is a **pure USB↔I2C bridge**. It is sensor-agnostic — it
> relays raw I2C transactions only. Register maps, power sequences, and value
> conversion belong to host-side driver code, not here.

## Requirements

ESP-IDF **v5.2+** (new `driver/i2c_master.h`) and esp_tinyusb **2.x**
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

`CMakeLists.txt` pins `COMPONENTS` to `main` plus its dependencies, so the build
does not compile the whole IDF component tree (esp_lcd, lwip, wifi_provisioning,
none of which this firmware links).

## Host tools

`tools/` drives the device over raw EP0 control transfers, so it needs **no
kernel I2C driver** and runs on Windows as well as Linux.

```bash
pip install pyusb libusb-package
python tools/bridge_smoketest.py     # EP0 round-trip, command dispatch, bus scan
python tools/bridge_debug.py [addr]  # raw esp_err_t, boot selftest bits, line levels
python tools/bridge_reboot.py        # reboot into ROM download mode, then `idf.py flash`
```

Bring-up procedure, expected output, and failure modes:
[`docs/BRINGUP.md`](docs/BRINGUP.md).

## Quick host check (Linux)

```bash
i2cdetect -l               # bridge listed as an i2c adapter
i2cdetect -y <N>           # slave addresses appear
i2cget -y <N> 0x68 0x00    # read a known register
```

## Docs

`docs/` describes **what the firmware does now and why** — no history, no status
reports.

- [`docs/README.md`](docs/README.md) — doc index
- [`docs/SPEC_BRIDGE.md`](docs/SPEC_BRIDGE.md) — architecture, hardware, scope, acceptance
- [`docs/USB_PROTOCOL.md`](docs/USB_PROTOCOL.md) — i2c-tiny-usb emulation contract, WCID
- [`docs/BRINGUP.md`](docs/BRINGUP.md) — host-side bring-up runbook

`notes/` is the other kind of writing: how we got here, including the dead ends.
Not a source of truth — [`notes/BRINGUP_JOURNAL.md`](notes/BRINGUP_JOURNAL.md).
