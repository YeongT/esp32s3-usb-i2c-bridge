// i2c-tiny-usb wire protocol constants.
//
// Authority (docs/USB_PROTOCOL.md — keep in sync):
//   - linux drivers/i2c/busses/i2c-tiny-usb.c
//   - harbaum/I2C-Tiny-USB reference firmware
//
// This header is pure protocol — no ESP-IDF, no TinyUSB includes.

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// --- Enumeration -----------------------------------------------------------
// Both pairs are in the kernel id_table; we ship the harbaum/FTDI pair.
#define I2C_TINY_USB_VID 0x0403
#define I2C_TINY_USB_PID 0xC631

// --- Control requests (bRequest) --------------------------------------------
#define CMD_ECHO       0
#define CMD_GET_FUNC   1
#define CMD_SET_DELAY  2
#define CMD_GET_STATUS 3
#define CMD_I2C_IO     4
// CMD_I2C_IO is OR-ed with these flags, so bRequest is one of 4/5/6/7.
#define CMD_I2C_IO_BEGIN (1u << 0) // issue START before this message
#define CMD_I2C_IO_END   (1u << 1) // issue STOP after this message

#define CMD_I2C_IO_MASK  (CMD_I2C_IO_BEGIN | CMD_I2C_IO_END)

// --- Message flags (wValue of CMD_I2C_IO) -----------------------------------
#define PROTO_I2C_M_RD 0x01 // read if set, write otherwise (linux I2C_M_RD)

// --- Status (CMD_GET_STATUS reply, 1 byte) -----------------------------------
#define STATUS_IDLE        0
#define STATUS_ADDRESS_ACK 1
#define STATUS_ADDRESS_NAK 2

// --- Functionality (CMD_GET_FUNC reply, __le32) ------------------------------
// I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL computed from current linux
// include/uapi/linux/i2c.h:
//   QUICK 0x00010000 | BYTE 0x00060000 | BYTE_DATA 0x00180000
//   | WORD_DATA 0x00600000 | PROC_CALL 0x00800000
//   | WRITE_BLOCK_DATA 0x02000000 | I2C_BLOCK 0x0C000000
//   | PEC 0x00000008 | I2C 0x00000001  =  0x0EFF0009
// Deliberately NOT advertised: I2C_FUNC_SMBUS_READ_BLOCK_DATA (needs
// I2C_M_RECV_LEN), 10BIT_ADDR, PROTOCOL_MANGLING, NOSTART — unimplemented.
#define PROTO_GET_FUNC_REPLY 0x0EFF0009u

// --- Limits -------------------------------------------------------------------
// Reference firmware caps a message at 255 bytes (len is a u8 there).
// We keep the same cap; larger requests are rejected at SETUP.
#define I2C_TINY_USB_MAX_MSG_LEN 255

#ifdef __cplusplus
}
#endif
