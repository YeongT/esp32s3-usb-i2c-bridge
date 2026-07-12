"""Read back what the I2C engine actually saw — raw esp_err_t + SDA/SCL levels.

CMD_GET_STATUS collapses every failure into ADDRESS_NAK, so a real wire NAK and
a driver-level rejection look identical from the host. This asks the firmware's
debug vendor command (CONFIG_BRIDGE_USB_DEBUG_CMD) for the underlying facts.

Run:
    python bridge_debug.py [addr]      # addr defaults to 0x68 (MPU6050)
"""

import sys
import usb.core

try:
    import libusb_package
    BACKEND = libusb_package.get_libusb1_backend()
except ImportError:
    BACKEND = None

VID, PID = 0x0403, 0xC631
DEBUG_CMD = 65  # CONFIG_BRIDGE_USB_DEBUG_CMD_CODE
CMD_GET_STATUS, CMD_I2C_IO = 3, 4
IO_BEGIN, IO_END = 1, 2
REQ_IN, REQ_OUT = 0xC1, 0x41

OPS = {0: "none", 1: "i2c_master_probe", 2: "i2c_master_transmit",
       3: "i2c_master_receive", 4: "i2c_master_transmit_receive"}
STATUS = {0: "IDLE", 1: "ADDRESS_ACK", 2: "ADDRESS_NAK"}

# esp_err_t values we care about telling apart (esp_err.h / esp_common).
ERRS = {
    0x0000: "ESP_OK",
    0x0101: "ESP_ERR_NO_MEM",
    0x0102: "ESP_ERR_INVALID_ARG",
    0x0103: "ESP_ERR_INVALID_STATE",
    0x0104: "ESP_ERR_INVALID_SIZE",
    0x0105: "ESP_ERR_NOT_FOUND",
    0x0106: "ESP_ERR_NOT_SUPPORTED",
    0x0107: "ESP_ERR_TIMEOUT",
    0x0108: "ESP_ERR_INVALID_RESPONSE",
    0x0109: "ESP_ERR_INVALID_CRC",
    0xFFFF: "ESP_FAIL (-1)",
}

addr = int(sys.argv[1], 0) if len(sys.argv) > 1 else 0x68

dev = usb.core.find(idVendor=VID, idProduct=PID, backend=BACKEND)
if dev is None:
    sys.exit(f"device {VID:04x}:{PID:04x} not found")


REPLY_LEN = 11
FLAG_INTERNAL_PULLUP = 1 << 0


def debug_read():
    d = bytes(dev.ctrl_transfer(REQ_IN, DEBUG_CMD, 0, 0, REPLY_LEN, timeout=2000))
    err = int.from_bytes(d[0:4], "little", signed=True)
    return err, d[4], d[5], d[6], d[7], d[8], d[9], d[10]


def selftest_verdict(name, bits, internal_pu):
    """bit0 idle, bit1 driven low, bit2 released, bit3 held against a pull-down.

    bit3 is the only bit that proves a pull-up. A pin with NO pull-up floats and
    still reads 1 on bits 0 and 2 - that false pass is what makes a dead bus look
    like a healthy one that merely NAKs.
    """
    idle, driven = bits & 1, (bits >> 1) & 1
    released, ext_pu = (bits >> 2) & 1, (bits >> 3) & 1
    if driven == 1:
        v = "*** CANNOT PULL LOW - this pin is not on the bus ***"
    elif ext_pu == 0 and not internal_pu:
        v = "*** NO PULL-UP AT ALL - line floats (reads 1 anyway!), bus is dead ***"
    elif ext_pu == 0:
        v = "no external pull-up - running on the ESP internal ~45k (ok on short wires)"
    elif idle == 0 or released == 0:
        v = "*** line stuck low ***"
    else:
        v = "OK - externally pulled up, and we can drive it low"
    print(f"    {name}  idle={idle} driven_low={driven} released={released} "
          f"ext_pullup={ext_pu}   {v}")


def show(label):
    err, op, sda, scl, st, sda_st, scl_st, flags = debug_read()
    name = ERRS.get(err & 0xFFFF if err >= 0 else 0xFFFF, f"0x{err & 0xFFFFFFFF:08X}")
    print(f"{label}")
    print(f"    last call   {OPS.get(op, op)}")
    print(f"    esp_err_t   {err}  ({name})")
    print(f"    status      {STATUS.get(st, st)}")
    # ASCII only: Windows consoles default to cp949/cp1252 and die on unicode.
    # A HIGH here is not proof of a pull-up - a floating pad reads 1 too. Only
    # the selftest's ext_pullup bit settles that.
    print(f"    SDA / SCL   {sda} / {scl}  (idle levels)")
    print()


err, op, sda, scl, st, sda_st, scl_st, flags = debug_read()
internal_pu = bool(flags & FLAG_INTERNAL_PULLUP)
print(f"firmware internal pull-ups: {'ON' if internal_pu else 'OFF'} "
      f"(CONFIG_BRIDGE_I2C_INTERNAL_PULLUP)")
print()
print("boot-time pin continuity selftest (before the I2C driver took the pads):")
selftest_verdict("SDA", sda_st, internal_pu)
selftest_verdict("SCL", scl_st, internal_pu)
print()

# Levels before we touch anything: this is the idle bus.
show("idle (no transaction yet):")

# Force a transmit to the target so last_err reflects a real data transfer.
dev.ctrl_transfer(REQ_OUT, CMD_I2C_IO | IO_BEGIN | IO_END, 0, addr, b"\x75",
                  timeout=2000)
show(f"after 1-byte write to 0x{addr:02X}:")
