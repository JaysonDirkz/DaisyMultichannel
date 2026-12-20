# seed_mch_usb_audio

DXC Mother as a class-compliant USB audio interface (USB Audio Class 1.0, no driver needed on Windows/macOS/Linux),
built on libDaisy's `daisy::UsbAudio` (`libDaisy/src/hid/usb_audio.*`).

- 48 kHz, 16 bit, default **6 in / 4 out**. USB channel n = DXC Mother channel n (audio callback index n+1;
  0–1 = the Seed's onboard codec, not used).
- On Windows: "Lijn (DXC Mother USB Audio)" and "Luidsprekers (DXC Mother USB Audio)".
- The layout is a setting (`UsbAudio::Config`, or `UsbAudio::SetLayout()` at run time, which re-enumerates).
  The serial number holds chip ID + layout (e.g. `330236195116-04x06b`), so Windows sees every layout as its own device.
- Measured (loopback cable out 1 → in 1, Windows WASAPI): 60 s, 0 glitches, +1 ppm, no FIFO underruns while streaming.
  Run-time switch to 6 out / 4 in: re-enumerated as a new device, 30 s, 0 glitches.

## Channel limits (USB Full-Speed)

USB Full-Speed allows 90% of each 1 ms frame for periodic (audio) traffic.

| Layout | Bytes/ms | Result on Windows |
|---|---|---|
| 6 in / 4 out, 4 in / 6 out | 960 | works, behind a hub and on a root port |
| 6 in / 6 out | 1152 | does not fit: behind a hub "Invalid device" unless playback opens first; on a root port the second stream is refused or never polled |
| 5 in / 5 out | 960 | Windows shared mode refuses (odd count, no standard speaker layout) |

## Build / flash

```sh
make -C ../../libDaisy   # libDaisy branch TDM_multichannel_audio
make                     # note: does not relink when only libdaisy.a changed: rm build/main.elf first
make program             # ST-Link (SWD)
make program-dfu         # USB DFU: hold BOOT, press RESET -- or: py tools/dfu_reset.py (no buttons)
```

## Tools (`tools/`, Python 3 + `pip install numpy sounddevice`)

- `loopback_test.py`: a different sine on every output, records all inputs; per input level, which output it hears,
  glitches and frequency error. Uses separate input/output streams (PortAudio duplex over two WASAPI devices hangs).
- `dfu_reset.py`: sends a magic DC value on outputs 1+2 (WASAPI exclusive, bit-exact) -> the unit reboots into the
  STM32 DFU bootloader, then `make program-dfu`.
- `peek.sh`: reads UsbAudio's state (FIFOs, clock lock, USB registers) over SWD (ST-Link) while it runs.

## How it works (see `libDaisy/src/hid/usb_audio.h`)

- UAC1 class on ST's USB device core: isochronous *synchronous* endpoints (EP 0x01 OUT, EP 0x81 IN) and FIFOs between
  USB and the audio callback.
  - The input terminal is "line" (0x0603) with no spatial layout. As "microphone" with a quad layout, Windows'
    shared-mode capture returned only silence (WDM-KS was fine).
  - An IN packet the host didn't fetch stays stuck in the OTG core, and ST's core doesn't forward "incomplete ISO IN".
    So the SOF handler disables/flushes/re-arms the endpoint after 2 idle frames (a few times per stream start).
- Clock lock: trims PLL3's fractional divider (feeds SAI1 + SAI2, so all codecs) so that the audio clock follows the
  host's 1 kHz SOF: exactly 48 frames per USB frame, no feedback endpoint, no resampling. It also corrects libDaisy's
  default 48014 Hz to exactly 48000 Hz. Measured trim: ≈ +26 ppm.
- LED: 4 Hz = waiting for USB / not locked, 1 Hz = locked, on with a short dip = streaming.
