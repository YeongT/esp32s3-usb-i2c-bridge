"""Ask the bridge to reboot into ROM serial download mode, then flash it.

Once the bridge is running, TinyUSB owns the USB PHY and there is no COM port —
reflashing would need the BOOT+RESET buttons. This sends the reboot vendor
command instead, so a board with unreachable buttons can still be updated.

    pip install pyusb libusb-package
    python tools/bridge_reboot.py
    idf.py -p COMx flash        # the port reappears within a second or two
"""

import sys
import time

import usb.core

try:
    import libusb_package
    BACKEND = libusb_package.get_libusb1_backend()
except ImportError:
    BACKEND = None

VID, PID = 0x0403, 0xC631
REBOOT_CODE = 64  # CONFIG_BRIDGE_USB_REBOOT_CMD_CODE
REQ_OUT = 0x41    # vendor request, recipient=interface

dev = usb.core.find(idVendor=VID, idProduct=PID, backend=BACKEND)
if dev is None:
    sys.exit(f"{VID:04x}:{PID:04x} not found — already in download mode?")

try:
    dev.ctrl_transfer(REQ_OUT, REBOOT_CODE, 0, 0, b"", timeout=2000)
except usb.core.USBError:
    # The device may reset before the status stage lands; that is a success.
    pass

print("reboot requested — waiting for the device to drop off the bus")
for _ in range(50):
    time.sleep(0.1)
    if usb.core.find(idVendor=VID, idProduct=PID, backend=BACKEND) is None:
        print("gone. it is in download mode now: idf.py -p COMx flash")
        sys.exit(0)

sys.exit("device still enumerated — reboot command did not take effect")
