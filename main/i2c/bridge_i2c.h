// I2C engine — executes i2c-tiny-usb message segments on the real bus.
//
// Segment semantics follow the wire protocol (docs/USB_PROTOCOL.md): each
// segment carries begin (START) / end (STOP) flags. The ESP-IDF i2c_master
// driver is transaction-atomic (START..STOP per call), so the write half of a
// write-then-read is DEFERRED and executed with the closing read as one
// transmit_receive (repeated START). Sequences the driver cannot put on the wire
// faithfully (write+write, multi-segment, zero-length prefix, read without STOP)
// are rejected with an honest NAK — the reference firmware re-addresses every
// message, which is not expressible here (docs/USB_PROTOCOL.md §트랜잭션 실행 모델).
//
// The IDF driver itself lives behind i2c_bus.h; this layer never touches it.
//
// NOT thread-safe by design: everything runs serialized in the TinyUSB task
// context (docs/SPEC_BRIDGE.md §4 재진입 안전).

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Init the master bus from Kconfig (GPIO, clock, pull-ups). Call once before USB.
esp_err_t bridge_i2c_init(void);

// Last transaction status: STATUS_IDLE / STATUS_ADDRESS_ACK / STATUS_ADDRESS_NAK
// (i2c_tiny_usb_proto.h). Latched by the calls below, read by CMD_GET_STATUS.
// Every failure collapses into ADDRESS_NAK — the protocol has no other answer.
// For the raw esp_err_t behind it, see i2c_bus_last_error() (i2c_bus.h).
uint8_t bridge_i2c_status(void);

// Execute / stage a WRITE segment. len==0 with begin&&end is an SMBus-quick
// probe (i2cdetect). Returns false on unsupported sequence or bus error;
// status is latched either way.
bool bridge_i2c_write(uint8_t addr, const uint8_t *data, uint16_t len,
                      bool begin, bool end);

// Execute a READ segment into `data`. A pending deferred write to the same
// address becomes the write half of a repeated-START write-then-read.
// On failure `data` is zero-filled so the EP0 IN stage can still complete
// (the host then sees STATUS_ADDRESS_NAK — reference firmware behavior).
bool bridge_i2c_read(uint8_t addr, uint8_t *data, uint16_t len,
                     bool begin, bool end);

// Drop any deferred segment and reset status to IDLE. Called on USB
// attach/detach so a half-staged transaction never leaks into the next
// session (docs/SPEC_BRIDGE.md §4 핫플러그).
void bridge_i2c_abort(void);

// Change SCL clock (Hz), clamped to a sane range. Backs CMD_SET_DELAY
// (kernel `delay` module param → 1e6/delay Hz).
void bridge_i2c_set_clock(uint32_t hz);

#ifdef __cplusplus
}
#endif
