# CLAUDE.md — esp32s3-usb-i2c-bridge

ESP-IDF firmware turning an ESP32-S3 into a USB → I2C bridge that the host sees
as a standard Linux `/dev/i2c-N` adapter via the in-kernel `i2c-tiny-usb`
protocol.

## What this repo is

- **Pure USB↔I2C bridge.** Relays raw I2C transactions (address, R/W, bytes).
- **Sensor-agnostic.** No register maps, power modes, or value conversion here —
  that logic lives in host-side driver code. Do not add it to this firmware.
- **ESP-IDF v5.2+**, C. Target: `esp32s3` (native USB-OTG, no external USB-serial).
- Deps: esp_tinyusb ^2.2.1 (TinyUSB ≥0.19 required — 0-endpoint vendor itf),
  `driver/i2c_master.h` (new driver; must not mix with legacy `driver/i2c.h`).

## Source of truth

- Firmware contract & acceptance: [`docs/SPEC_BRIDGE.md`](docs/SPEC_BRIDGE.md)
- USB protocol detail (control transfers, funcs, status): [`docs/USB_PROTOCOL.md`](docs/USB_PROTOCOL.md)

Read those before writing driver code. Keep them in sync with the code.

## Layout

```
CMakeLists.txt              project entry (needs $IDF_PATH)
sdkconfig.defaults          committed defaults; generated sdkconfig gitignored
main/
  main.c                    app_main: i2c init → usb init
  Kconfig.projbuild         usb identity/wcid, pins/clock/timeout/set-delay
  proto/
    i2c_tiny_usb_proto.h    wire protocol constants only
  usb/
    usb_descriptors.c/.h    enumeration identity (VID/PID, 0-EP vendor itf)
    usb_wcid.c/.h           MS OS 2.0 + BOS: Windows auto-binds WinUSB
    usb_reboot.c/.h         vendor cmd: reboot into ROM download mode
    bridge_usb.c/.h         EP0 stage machine, CMD_* dispatch, mount hooks
  i2c/
    bridge_i2c.c/.h         i2c engine: deferred segments, status latch,
                            dev-handle cache, bus recovery
tools/
  bridge_smoketest.py       host-side EP0 test (pyusb; no kernel driver needed)
docs/                       spec (source of truth)
```

Headers are included path-qualified from the component root (`#include
"usb/usb_wcid.h"`), so a new subfolder needs no CMake include-dir change — only
its `.c` files added to `main/CMakeLists.txt`.

## Conventions

- Commit format: `type: lowercase description` (feat/fix/refactor/docs/chore/...).
- Small focused files. Handle I2C/USB errors — never report a NAK or timeout as
  success (the host must be able to surface `-ENXIO`/`-EIO`).
- Config lives in `sdkconfig.defaults`, not hardcoded. GPIO pins are parameters.

## Build

```bash
. $IDF_PATH/export.sh
idf.py set-target esp32s3
idf.py build
```
