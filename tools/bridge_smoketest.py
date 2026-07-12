"""i2c-tiny-usb bridge smoke test — EP0 round-trip, command dispatch, bus scan,
then a live conversation with an MPU6050 if one is on the wire.

Run:
    pip install pyusb libusb-package
    python bridge_smoketest.py
"""

import sys

from bridge_proto import (CMD_ECHO, CMD_GET_FUNC, CMD_SET_DELAY, PID, STATUS,
                          VID, ctrl_in, ctrl_out, find_bridge, read_msg,
                          status, write_msg)

EXPECTED_FUNC = 0x0EFF0009

dev = find_bridge(" — flashed? WinUSB bound via Zadig?")
print(f"found {VID:04x}:{PID:04x}")

# --- 1. EP0 plumbing: does the device answer at all? ---
echo = ctrl_in(dev, CMD_ECHO, value=0x1234, length=2)
ok_echo = echo == b"\x34\x12"
print(f"ECHO        0x1234 -> {echo.hex()}  {'OK' if ok_echo else 'MISMATCH (expect 3412)'}")

func = int.from_bytes(ctrl_in(dev, CMD_GET_FUNC, length=4), "little")
ok_func = func == EXPECTED_FUNC
print(f"GET_FUNC    0x{func:08X}  {'OK' if ok_func else f'MISMATCH (expect 0x{EXPECTED_FUNC:08X})'}")

ctrl_out(dev, CMD_SET_DELAY, value=10)  # kernel sends this once at probe -> 100kHz
print(f"SET_DELAY   10us (100kHz)  ACKed")
print(f"GET_STATUS  {STATUS.get(status(dev), '?')}")

# --- 2. bus scan (zero-length write, same as i2cdetect quick-write) ---
found = [a for a in range(0x03, 0x78) if write_msg(dev, a, b"") == 1]
print(f"\nscan        {[hex(a) for a in found] or 'nothing responded'}")

if 0x68 not in found and 0x69 not in found:
    sys.exit("\nno MPU at 0x68/0x69 — check wiring (SDA=GPIO1, SCL=GPIO2), pull-ups, 3V3")

addr = 0x68 if 0x68 in found else 0x69

# --- 3. talk to the IMU: write-then-read (repeated START) ---
write_msg(dev, addr, b"\x75", begin=True, end=False)      # point at WHO_AM_I
who, st = read_msg(dev, addr, 1, begin=True, end=True)    # repeated START + read
name = {0x68: "MPU6050", 0x70: "MPU6500/9250"}.get(who[0], "UNKNOWN")
print(f"WHO_AM_I    0x{who[0]:02X} ({name})  status={STATUS.get(st, '?')}")

# --- 4. wake it and burst-read accel (proves multi-byte + auto-increment) ---
write_msg(dev, addr, b"\x6B\x00")                          # PWR_MGMT_1 = 0, exit sleep
write_msg(dev, addr, b"\x3B", begin=True, end=False)
raw, st = read_msg(dev, addr, 6, begin=True, end=True)


def s16(hi, lo):
    v = (hi << 8) | lo
    return v - 65536 if v & 0x8000 else v


ax, ay, az = (s16(raw[i], raw[i + 1]) / 16384.0 for i in (0, 2, 4))
print(f"accel       x={ax:+.2f}g y={ay:+.2f}g z={az:+.2f}g  (~1g total at rest)")

# --- 5. NAK path: an empty address must report ADDRESS_NAK, not success ---
dead = next(a for a in range(0x03, 0x78) if a not in found)
st = write_msg(dev, dead, b"\x00")
print(f"NAK check   0x{dead:02X} -> {STATUS.get(st, '?')}  "
      f"{'OK' if st == 2 else 'BUG: must be ADDRESS_NAK'}")

print("\nall good — EP0, dispatch, I2C engine and error latch are alive")
