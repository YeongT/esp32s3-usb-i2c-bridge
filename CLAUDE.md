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
- USB protocol detail (control transfers, funcs, status, WCID): [`docs/USB_PROTOCOL.md`](docs/USB_PROTOCOL.md)
- Host-side bring-up (tools, expected output, failure modes): [`docs/BRINGUP.md`](docs/BRINGUP.md)

Read those before writing driver code. Keep them in sync with the code.

## Layout

```text
CMakeLists.txt              project entry (needs $IDF_PATH); pins COMPONENTS to
                            main + deps, so the IDF tree is not built wholesale
sdkconfig.defaults          committed defaults; generated sdkconfig gitignored
main/
  main.c                    app_main: clear download-boot latch → i2c → usb
  Kconfig.projbuild         usb identity/wcid/vendor cmds, pins/clock/timeout
  proto/
    i2c_tiny_usb_proto.h    wire protocol constants only
  usb/
    usb_descriptors.c/.h    enumeration identity (VID/PID, 0-EP vendor itf,
                            serial from the eFuse MAC)
    usb_wcid.c/.h           MS OS 2.0 + BOS: Windows auto-binds WinUSB
    usb_reboot.c/.h         vendor cmd: reboot into ROM download mode
    usb_debug.c/.h          vendor cmd: raw esp_err_t + SDA/SCL line levels
    bridge_usb.c/.h         EP0 stage machine, CMD_* dispatch, mount hooks
  i2c/
    bridge_i2c.c/.h         protocol layer: deferred segments, STATUS latch
    i2c_bus.c/.h            IDF driver adapter: handle cache, post-failure bus
                            reset (mandatory — see below), raw error capture
tools/
  bridge_smoketest.py       host-side EP0 test (pyusb; no kernel driver needed)
  bridge_reboot.py          send the reboot vendor cmd, then `idf.py flash`
  bridge_debug.py           read raw i2c error + line levels off the device
docs/                       spec + bring-up runbook (source of truth)
```

Headers are included path-qualified from the component root (`#include
"usb/usb_wcid.h"`), so a new subfolder needs no CMake include-dir change — only
its `.c` files added to `main/CMakeLists.txt`.

## Conventions

- Commit format: `type: lowercase description` (feat/fix/refactor/docs/chore/...).
- Small focused files. Handle I2C/USB errors — never report a NAK or timeout as
  success (the host must be able to surface `-ENXIO`/`-EIO`).
- Config lives in `sdkconfig.defaults`, not hardcoded. GPIO pins are parameters.

### Invariants — do not "simplify" these away

- **Reset the I2C bus after EVERY failed transfer, not just timeouts**
  (`i2c_bus.c` → `finish()`). `esp_driver_i2c`'s FSM does not survive a NAK: the
  next transfer either returns `ESP_ERR_INVALID_STATE` without touching the wire,
  or clocks out the *previous* transaction's residual byte instead of the address
  it was given — so a scan "finds" devices that never answered
  ([esp-idf#14343](https://github.com/espressif/esp-idf/issues/14343),
  [#14030](https://github.com/espressif/esp-idf/issues/14030)). This device NAKs
  by design (one `i2cdetect` = ~110 NAKs), so this is correctness, not hygiene.
- **`FORCE_DOWNLOAD_BOOT` is set only on host request, and cleared unconditionally
  at `app_main`.** It is an RTC-domain latch that outlives a CPU reset — leaving it
  set wedges the board into ROM download mode on every boot until power is pulled.
- **The WCID compatible ID must stay at DEVICE scope** (`usb_wcid.c`: set header →
  compatible ID, with no configuration/function subset around it). This device is
  single-interface with `bDeviceClass 0` and no IAD, so Windows never loads
  `usbccgp` and no *function* PDO exists — a function-scoped compatible ID lands
  on nothing, `MS_COMP_WINUSB` never reaches the device node, and Windows parks the
  device at code 28 with no driver. The descriptors still validate clean, so this
  is invisible from the device side. Do not "fix" this by copying TinyUSB's
  `webusb_serial` example: that one is composite, which is why its subsets work.
- **The 1-byte `STATUS` cannot express why a transfer failed.** Keep the raw
  `esp_err_t` reachable (`usb_debug.c`) — there is no serial console once TinyUSB
  owns the USB PHY, so it is the only observability this device has.
- **`ESP_ERR_INVALID_STATE` (259) is also what a perfectly ordinary address NAK
  returns.** `i2c_master_transmit()` collapses *any* non-`DONE` outcome into it
  (`i2c_master.c`: `if (status != I2C_STATUS_DONE) ret = ESP_ERR_INVALID_STATE`),
  and a NAK sets `I2C_STATUS_ACK_ERROR`. So seeing it in the debug readback does
  NOT mean the FSM is wedged — on a bus with nothing attached it is the expected
  reply, and it is indistinguishable from the wedged-FSM case above by error code
  alone. Judge by the boot selftest bits and whether a scan returns phantoms.
- **`CONFIG_BRIDGE_I2C_INTERNAL_PULLUP` is load-bearing, not a nicety.** The
  bring-up board has no external pull-up on GPIO 1/2; the internal ~45k is the
  only one. With it off, both lines float and every transfer fails — and the
  failure *looks like a healthy bus*, because a floating ESP32-S3 pad still reads
  HIGH. It is pinned in `sdkconfig.defaults`; a stale generated `sdkconfig` with
  it cleared is exactly how this was lost once. Corollary: **a HIGH line level is
  never evidence of a pull-up.** Only the boot selftest's pull-down bit
  (`i2c_bus.c` → `probe_pin()`, bit3) proves one exists — do not "simplify" that
  probe back to reading idle levels.

