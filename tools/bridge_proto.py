"""Shared host-side layer for the bridge tools: device lookup + EP0 helpers.

Everything here talks to the firmware over raw EP0 control transfers, so the
tools need no kernel i2c driver and run on Windows. Protocol reference:
docs/USB_PROTOCOL.md.

Setup:
    pip install pyusb libusb-package
    # Windows: bind WinUSB to the device once, with Zadig (https://zadig.akeo.ie):
    #   Options > List All Devices > pick 0403:C631 > install WinUSB
"""

import sys

import usb.core

try:  # ships its own libusb-1.0 DLL, so Windows needs no system-wide install
    import libusb_package
    BACKEND = libusb_package.get_libusb1_backend()
except ImportError:
    BACKEND = None

VID, PID = 0x0403, 0xC631

CMD_ECHO, CMD_GET_FUNC, CMD_SET_DELAY, CMD_GET_STATUS, CMD_I2C_IO = 0, 1, 2, 3, 4
IO_BEGIN, IO_END = 1, 2
I2C_M_RD = 0x01

REBOOT_CMD = 64  # CONFIG_BRIDGE_USB_REBOOT_CMD_CODE
DEBUG_CMD = 65   # CONFIG_BRIDGE_USB_DEBUG_CMD_CODE

# vendor request, recipient=interface — same as the kernel driver
REQ_IN, REQ_OUT = 0xC1, 0x41

TIMEOUT_MS = 2000

STATUS = {0: "IDLE", 1: "ADDRESS_ACK", 2: "ADDRESS_NAK"}

# INVALID_STATE is NOT only a driver-level rejection: i2c_master_transmit() maps
# every non-DONE outcome to it, and a plain address NAK is one of those. On a bus
# with nothing attached it is the normal answer.
ERRS = {
    0x0000: "ESP_OK",
    0x0101: "ESP_ERR_NO_MEM",
    0x0102: "ESP_ERR_INVALID_ARG",
    0x0103: "ESP_ERR_INVALID_STATE (also a plain address NAK)",
    0x0104: "ESP_ERR_INVALID_SIZE",
    0x0105: "ESP_ERR_NOT_FOUND",
    0x0106: "ESP_ERR_NOT_SUPPORTED",
    0x0107: "ESP_ERR_TIMEOUT",
    0x0108: "ESP_ERR_INVALID_RESPONSE",
    0x0109: "ESP_ERR_INVALID_CRC",
    0xFFFF: "ESP_FAIL (-1)",
}


def err_name(err):
    """Name for a signed esp_err_t as the firmware reported it."""
    return ERRS.get(err & 0xFFFF if err >= 0 else 0xFFFF, f"0x{err & 0xFFFFFFFF:08X}")


def find_bridge(hint=""):
    dev = usb.core.find(idVendor=VID, idProduct=PID, backend=BACKEND)
    if dev is None:
        sys.exit(f"device {VID:04x}:{PID:04x} not found{hint}")
    return dev


def device_present():
    return usb.core.find(idVendor=VID, idProduct=PID, backend=BACKEND) is not None


def ctrl_in(dev, req, value=0, index=0, length=1):
    return bytes(dev.ctrl_transfer(REQ_IN, req, value, index, length,
                                   timeout=TIMEOUT_MS))


def ctrl_out(dev, req, value=0, index=0, data=None):
    return dev.ctrl_transfer(REQ_OUT, req, value, index, data or b"",
                             timeout=TIMEOUT_MS)


def status(dev):
    return ctrl_in(dev, CMD_GET_STATUS, length=1)[0]


def write_msg(dev, addr, data, begin=True, end=True):
    req = CMD_I2C_IO | (IO_BEGIN if begin else 0) | (IO_END if end else 0)
    ctrl_out(dev, req, value=0, index=addr, data=data)
    return status(dev)


def read_msg(dev, addr, n, begin=True, end=True):
    req = CMD_I2C_IO | (IO_BEGIN if begin else 0) | (IO_END if end else 0)
    data = ctrl_in(dev, req, value=I2C_M_RD, index=addr, length=n)
    return data, status(dev)
