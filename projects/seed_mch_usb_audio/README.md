# seed_mch_usb_audio

DXC Mother as a class-compliant USB audio interface (USB Audio Class 1.0, no driver needed on Windows/macOS/Linux).

- 48 kHz, 16 bit, **6 in / 4 out**: USB inputs 1–6 = DXC Mother inputs 1–6, USB outputs 1–4 = DXC Mother outputs 1–4.
  (Audio callback indices 2.. ; 0–1 = the Seed's onboard codec, not used.)
- On Windows: "Lijn (DXC Mother USB Audio)" and "Luidsprekers (DXC Mother USB Audio)".
- Serial number = chip unique ID + channel layout + descriptor revision (e.g. `330236195116-04x06b`), so several units can be
  connected at once and Windows gets a fresh device when the layout changes (it caches endpoints per serial).
- Measured (loopback cable out 1 → in 1, Windows WASAPI, unit behind a USB hub): 2 min, 0 glitches, 0 ppm, no FIFO underruns.

## Channel limits (USB Full-Speed)

| Layout | Bytes/ms | Result on Windows behind a hub |
|---|---|---|
| 4 in / 4 out | 768 | works |
| 6 in / 4 out | 960 | works (default) |
| 6 in / 6 out | 1152 | only if playback is opened *before* recording; otherwise "Invalid device" (USB bandwidth scheduling) |
| 5 in / 5 out | 960 | Windows shared mode refuses (odd count, no standard speaker layout) |

Untested: 6×6 on a root port of the PC without hub. Change `uac::kOutCh` / `uac::kInCh` (`usb_audio.h`) and `kOutMap` / `kInMap` (`main.cpp`).

## Build / flash

```sh
make                # needs libDaisy built (branch TDM_multichannel_audio, USBD_MAX_NUM_INTERFACES = 3)
make program        # ST-Link (SWD)
make program-dfu    # USB DFU: hold BOOT, press RESET -- or: py tools/dfu_reset.py (no buttons)
```

## Tools (`tools/`, Python 3 + `pip install numpy sounddevice`)

- `loopback_test.py`: a different sine on every output, records all inputs; per input level, which output it hears,
  glitches and frequency error. Uses separate input/output streams (PortAudio duplex over two WASAPI devices hangs).
- `dfu_reset.py`: sends a magic DC value on outputs 1+2 (WASAPI exclusive, bit-exact) -> the unit reboots into the
  STM32 DFU bootloader, then `make program-dfu`.
- `peek.sh`: reads firmware counters, clock-lock state and USB registers over SWD (ST-Link) while it runs.

## How it works

- `usb_audio.*`: UAC1 class on ST's USB device core from libDaisy: descriptors, isochronous endpoints
  (EP 0x01 OUT, EP 0x81 IN, *synchronous*), FIFOs between USB and the audio callback.
  - The input terminal is "line" (0x0603) with no spatial layout. As "microphone" with a quad layout, Windows'
    shared-mode capture returned only silence (WDM-KS was fine).
  - An IN packet the host didn't fetch stays stuck in the OTG core, and ST's core doesn't forward "incomplete ISO IN".
    So the SOF handler disables/flushes/re-arms the endpoint after 2 idle frames (happens a few times per stream start).
- `clock_lock.*`: trims PLL3's fractional divider (feeds SAI1 + SAI2, so all codecs) so that the audio clock follows
  the host's 1 kHz SOF. That's why the endpoints can be synchronous: exactly 48 frames per USB frame, no feedback
  endpoint, no resampling. It also corrects libDaisy's default 48014 Hz to exactly 48000 Hz. Measured trim: ≈ +26 ppm.
- LED: 4 Hz = waiting for USB / not locked, 1 Hz = locked, on with a short dip = streaming.

## libDaisy change

`src/usbd/usbd_conf.h`: `USBD_MAX_NUM_INTERFACES` 1 → 3 (the ST core refuses requests for interface numbers above it;
audio needs 0..2). Harmless for the CDC projects.
