"""Reboot a DXC Mother USB audio unit into the STM32 DFU bootloader (no BOOT button needed), then you can
run `make program-dfu`. Sends the magic DC values on playback channels 1+2 in WASAPI exclusive mode
(bit-exact). See uac::kMagic1/kMagic2 in usb_audio.h.

    py tools/dfu_reset.py [--device "DXC Mother"]
"""
import argparse
import sys

import numpy as np
import sounddevice as sd

KMAGIC1, KMAGIC2 = 0x5A3C, -0x2B71

ap = argparse.ArgumentParser()
ap.add_argument("--device", default="DXC Mother")
a = ap.parse_args()

dev = None
for i, d in enumerate(sd.query_devices()):
    if a.device.lower() in d["name"].lower() and d["max_output_channels"] > 0 \
            and "wasapi" in sd.query_hostapis(d["hostapi"])["name"].lower():
        dev = i
        break
if dev is None:
    sys.exit("device not found")
nch = sd.query_devices(dev)["max_output_channels"]
buf = np.zeros((48000 // 2, nch), np.int16)
buf[:, 0] = KMAGIC1
if nch > 1:
    buf[:, 1] = KMAGIC2
print(f"sending DFU request to [{dev}] {sd.query_devices(dev)['name']}")
try:
    sd.play(buf, samplerate=48000, device=dev, extra_settings=sd.WasapiSettings(exclusive=True))
    sd.wait()
except sd.PortAudioError as e:
    print("stream ended:", e)  # expected when the device drops off the bus
print("done; the unit should now show up as 'DFU in FS Mode'")
