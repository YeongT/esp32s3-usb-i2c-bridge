# CLAUDE.md — esp32s3-usb-i2c-bridge

ESP-IDF firmware turning an ESP32-S3 into a USB → I2C bridge that the host sees
as a standard Linux `/dev/i2c-N` adapter via the in-kernel `i2c-tiny-usb`
protocol.

## What this repo is

- **Pure USB↔I2C bridge.** Relays raw I2C transactions (address, R/W, bytes).
- **Sensor-agnostic.** No register maps, power modes, or value conversion here —
  that logic lives in host-side driver code. Do not add it to this firmware.
- **ESP-IDF v5.x**, C. Target: `esp32s3` (native USB-OTG, no external USB-serial).

## Source of truth

- Firmware contract & acceptance: [`docs/SPEC_BRIDGE.md`](docs/SPEC_BRIDGE.md)
- USB protocol detail (control transfers, funcs, status): [`docs/USB_PROTOCOL.md`](docs/USB_PROTOCOL.md)

Read those before writing driver code. Keep them in sync with the code.

## Layout

```
CMakeLists.txt        project entry (needs $IDF_PATH)
sdkconfig.defaults    committed defaults; generated sdkconfig is gitignored
main/main.c           app_main — bootstrap placeholder, no driver yet
docs/                 spec (source of truth)
```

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
