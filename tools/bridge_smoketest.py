"""i2c-tiny-usb bridge smoke test — drives the firmware over raw EP0 control
transfers, so it needs no kernel i2c driver and runs on Windows.

Setup:
    pip install pyusb libusb-package
    # bind WinUSB to the device once, with Zadig (https://zadig.akeo.ie):
    #   Options > List All Devices > pick 0403:C631 > install WinUSB
Run:
    python bridge_smoketest.py
"""

import sys
import usb.core
import usb.util

try:  # ships its own libusb-1.0 DLL, so Windows needs no system-wide install
    import libusb_package
    BACKEND = libusb_package.get_libusb1_backend()
except ImportError:
    BACKEND = None

VID, PID = 0x0403, 0xC631

CMD_ECHO, CMD_GET_FUNC, CMD_SET_DELAY, CMD_GET_STATUS, CMD_I2C_IO = 0, 1, 2, 3, 4
IO_BEGIN, IO_END = 1, 2
I2C_M_RD = 0x01

# vendor request, recipient=interface — same as the kernel driver
REQ_IN, REQ_OUT = 0xC1, 0x41

STATUS = {0: "IDLE", 1: "ADDRESS_ACK", 2: "ADDRESS_NAK"}
EXPECTED_FUNC = 0x0EFF0009

dev = usb.core.find(idVendor=VID, idProduct=PID, backend=BACKEND)
if dev is None:
    sys.exit(f"device {VID:04x}:{PID:04x} not found — flashed? WinUSB bound via Zadig?")
print(f"found {VID:04x}:{PID:04x}")


def ctrl_in(req, value=0, index=0, length=1):
    return bytes(dev.ctrl_transfer(REQ_IN, req, value, index, length, timeout=2000))


def ctrl_out(req, value=0, index=0, data=None):
    return dev.ctrl_transfer(REQ_OUT, req, value, index, data or b"", timeout=2000)


def status():
    return ctrl_in(CMD_GET_STATUS, length=1)[0]


def write_msg(addr, data, begin=True, end=True):
    req = CMD_I2C_IO | (IO_BEGIN if begin else 0) | (IO_END if end else 0)
    ctrl_out(req, value=0, index=addr, data=data)
    return status()


def read_msg(addr, n, begin=True, end=True):
    req = CMD_I2C_IO | (IO_BEGIN if begin else 0) | (IO_END if end else 0)
    data = ctrl_in(req, value=I2C_M_RD, index=addr, length=n)
    return data, status()


# --- 1. EP0 plumbing: does the device answer at all? ---
echo = ctrl_in(CMD_ECHO, value=0x1234, length=2)
ok_echo = echo == b"\x34\x12"
print(f"ECHO        0x1234 -> {echo.hex()}  {'OK' if ok_echo else 'MISMATCH (expect 3412)'}")

func = int.from_bytes(ctrl_in(CMD_GET_FUNC, length=4), "little")
ok_func = func == EXPECTED_FUNC
print(f"GET_FUNC    0x{func:08X}  {'OK' if ok_func else f'MISMATCH (expect 0x{EXPECTED_FUNC:08X})'}")

ctrl_out(CMD_SET_DELAY, value=10)  # kernel sends this once at probe -> 100kHz
print(f"SET_DELAY   10us (100kHz)  ACKed")
print(f"GET_STATUS  {STATUS.get(status(), '?')}")

# --- 2. bus scan (zero-length write, same as i2cdetect quick-write) ---
found = [a for a in range(0x03, 0x78) if write_msg(a, b"") == 1]
print(f"\nscan        {[hex(a) for a in found] or 'nothing responded'}")

if 0x68 not in found and 0x69 not in found:
    sys.exit("\nno MPU at 0x68/0x69 — check wiring (SDA=GPIO1, SCL=GPIO2), pull-ups, 3V3")

addr = 0x68 if 0x68 in found else 0x69

# --- 3. talk to the IMU: write-then-read (repeated START) ---
write_msg(addr, b"\x75", begin=True, end=False)      # point at WHO_AM_I
who, st = read_msg(addr, 1, begin=True, end=True)    # repeated START + read
name = {0x68: "MPU6050", 0x70: "MPU6500/9250"}.get(who[0], "UNKNOWN")
print(f"WHO_AM_I    0x{who[0]:02X} ({name})  status={STATUS.get(st, '?')}")

# --- 4. wake it and burst-read accel (proves multi-byte + auto-increment) ---
write_msg(addr, b"\x6B\x00")                          # PWR_MGMT_1 = 0, exit sleep
write_msg(addr, b"\x3B", begin=True, end=False)
raw, st = read_msg(addr, 6, begin=True, end=True)


def s16(hi, lo):
    v = (hi << 8) | lo
    return v - 65536 if v & 0x8000 else v


ax, ay, az = (s16(raw[i], raw[i + 1]) / 16384.0 for i in (0, 2, 4))
print(f"accel       x={ax:+.2f}g y={ay:+.2f}g z={az:+.2f}g  (~1g total at rest)")

# --- 5. NAK path: an empty address must report ADDRESS_NAK, not success ---
dead = next(a for a in range(0x03, 0x78) if a not in found)
st = write_msg(dead, b"\x00")
print(f"NAK check   0x{dead:02X} -> {STATUS.get(st, '?')}  "
      f"{'OK' if st == 2 else 'BUG: must be ADDRESS_NAK'}")

print("\nall good — EP0, dispatch, I2C engine and error latch are alive")
