// ESP-IDF i2c_master adapter — the only place that talks to the IDF driver.
//
// Split out of bridge_i2c.c so the protocol layer above deals in "did this
// transfer work", not in driver quirks. Everything specific to esp_driver_i2c
// lives here: the per-address device-handle cache, the clock change that makes
// those handles stale, the mandatory bus reset after a failure, and the raw
// esp_err_t bookkeeping the protocol's 1-byte STATUS cannot express.
//
// NOT thread-safe by design: everything runs serialized in the TinyUSB task
// (docs/SPEC_BRIDGE.md §4 재진입 안전).

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Which driver call produced the last result (i2c_bus_last_error).
typedef enum {
    I2C_BUS_OP_NONE = 0,
    I2C_BUS_OP_PROBE = 1,
    I2C_BUS_OP_WRITE = 2,
    I2C_BUS_OP_READ = 3,
    I2C_BUS_OP_WRITE_READ = 4,
} i2c_bus_op_t;

// Create the master bus from Kconfig (GPIO, clock, pull-ups). Call once.
esp_err_t i2c_bus_init(void);

// Change SCL clock (Hz), clamped to 10k..400k. Cached device handles are
// re-created lazily on next use.
void i2c_bus_set_clock(uint32_t hz);

// Transfers. Each returns the driver's raw esp_err_t, records it for
// i2c_bus_last_error(), and resets the bus on any failure (see i2c_bus.c —
// the driver's FSM does not survive a NAK).
esp_err_t i2c_bus_probe(uint8_t addr);                              // zero-length
esp_err_t i2c_bus_write(uint8_t addr, const uint8_t *data, uint16_t len);
esp_err_t i2c_bus_read(uint8_t addr, uint8_t *data, uint16_t len);
esp_err_t i2c_bus_write_read(uint8_t addr,
                             const uint8_t *wdata, uint16_t wlen,
                             uint8_t *rdata, uint16_t rlen); // repeated START

// Raw esp_err_t of the last transfer, plus which call it was. The protocol's
// STATUS byte collapses every failure into ADDRESS_NAK, so a wire NAK and a
// driver-level rejection are indistinguishable from the host without this.
// Backs CONFIG_BRIDGE_USB_DEBUG_CMD (main/usb/usb_debug.h).
esp_err_t i2c_bus_last_error(i2c_bus_op_t *op);

// Idle levels of the SDA/SCL pads, straight from the GPIO input register (the
// I2C peripheral owning a pin does not disable its input path). LOW means
// something is holding the bus down. HIGH does NOT prove the bus is pulled up:
// an un-pulled-up pad floats and still reads 1 — use the selftest's bit3 for
// that. Backs CONFIG_BRIDGE_USB_DEBUG_CMD.
void i2c_bus_line_levels(uint8_t *sda, uint8_t *scl);

// Boot-time pin continuity result, captured by i2c_bus_init() before the I2C
// driver claimed the pads. Four bits per pin:
//
//   bit0  idle level, no internal pulls      (1 = reads high; proves nothing)
//   bit1  level while the pin was driven LOW (0 = we really own the wire)
//   bit2  level after release                (1 = something restored it)
//   bit3  level with an internal PULL-DOWN   (1 = a real external pull-up exists)
//
// 0b1101 is a healthy externally-pulled-up bus. bit1 stuck at 1 means the pad
// will not go low — the pin is not on the wire we think it is. bit3 clear means
// there is no external pull-up: legal only while i2c_bus_internal_pullup() is
// true, and a silent killer otherwise (see probe_pin in i2c_bus.c).
// Backs CONFIG_BRIDGE_USB_DEBUG_CMD.
void i2c_bus_selftest(uint8_t *sda, uint8_t *scl);

// Whether this build enabled the ESP32-S3 internal (~45k) pull-ups on SDA/SCL
// (CONFIG_BRIDGE_I2C_INTERNAL_PULLUP). Reported to the host so "no external
// pull-up" can be read as either "fine, the internal one carries the bus" or
// "this bus has no pull-up at all", which look identical on the wire.
bool i2c_bus_internal_pullup(void);

#ifdef __cplusplus
}
#endif
