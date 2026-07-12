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

from bridge_proto import REBOOT_CMD, ctrl_out, device_present, find_bridge

dev = find_bridge(" — already in download mode?")

try:
    ctrl_out(dev, REBOOT_CMD)
except usb.core.USBError:
    # The device may reset before the status stage lands; that is a success.
    pass

print("reboot requested — waiting for the device to drop off the bus")
for _ in range(50):
    time.sleep(0.1)
    if not device_present():
        print("gone. it is in download mode now: idf.py -p COMx flash")
        sys.exit(0)

sys.exit("device still enumerated — reboot command did not take effect")
