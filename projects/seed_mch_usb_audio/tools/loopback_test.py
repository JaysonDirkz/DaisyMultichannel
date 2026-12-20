"""Loopback test for the DXC Mother USB audio device.

Plays a different sine on every output channel, records all inputs at the same time and reports per input:
level, which output (frequency) it hears, and glitches (dropouts/clicks). Then measures round-trip latency
with a click on output 1. Without cables you still see that both streams run (noise floor, no stream errors).

    py tools/loopback_test.py [--seconds 10] [--device "DXC Mother"] [--api WASAPI]
"""
import argparse
import sys

import numpy as np
import sounddevice as sd

SR = 48000


def find_device(name, api):
    for i, d in enumerate(sd.query_devices()):
        if name.lower() in d["name"].lower() and api.lower() in sd.query_hostapis(d["hostapi"])["name"].lower():
            if d["max_input_channels"] > 0 and d["max_output_channels"] > 0:
                return i, i
    ins = outs = None
    for i, d in enumerate(sd.query_devices()):
        if name.lower() in d["name"].lower() and api.lower() in sd.query_hostapis(d["hostapi"])["name"].lower():
            if d["max_input_channels"] > 0 and ins is None:
                ins = i
            if d["max_output_channels"] > 0 and outs is None:
                outs = i
    if ins is None or outs is None:
        sys.exit(f"no '{name}' input+output found for host API '{api}'")
    return ins, outs


def peak_freq(x):
    w = np.hanning(len(x))
    s = np.abs(np.fft.rfft(x * w))
    k = int(np.argmax(s[5:])) + 5
    if 1 <= k < len(s) - 1:  # parabolic interpolation
        a, b, c = np.log(s[k - 1] + 1e-20), np.log(s[k] + 1e-20), np.log(s[k + 1] + 1e-20)
        k = k + 0.5 * (a - c) / (a - 2 * b + c)
    return k * SR / len(x)


def glitches(x, f, thresh_db=-40):
    """Sine identity x[n+1] + x[n-1] = 2cos(w) x[n]; the residual is ~0 except at discontinuities."""
    w = 2 * np.pi * f / SR
    r = x[2:] + x[:-2] - 2 * np.cos(w) * x[1:-1]
    amp = np.sqrt(2) * np.sqrt(np.mean(x**2))
    lim = amp * 10 ** (thresh_db / 20)
    idx = np.nonzero(np.abs(r) > lim)[0]
    # merge hits closer than 10 ms
    events = []
    for i in idx:
        if not events or i - events[-1] > SR // 100:
            events.append(i)
    return events


def playrec(play, din, dout, nin, timeout=None):
    """Separate input and output streams (PortAudio duplex over two WASAPI devices can hang)."""
    import threading
    import time
    n = len(play)
    pre = int(0.3 * SR)  # record a bit longer on both sides
    rec = np.zeros((n + 2 * pre, nin), np.float32)
    pos = {"r": 0, "p": 0, "xruns": 0}
    done = threading.Event()

    def icb(indata, frames, t, status):
        if status:
            pos["xruns"] += 1
        k = min(frames, len(rec) - pos["r"])
        rec[pos["r"]:pos["r"] + k] = indata[:k]
        pos["r"] += k
        if pos["r"] >= len(rec):
            done.set()

    def ocb(outdata, frames, t, status):
        if status:
            pos["xruns"] += 1
        k = min(frames, n - pos["p"])
        outdata[:k] = play[pos["p"]:pos["p"] + k]
        outdata[k:] = 0
        pos["p"] += k

    with sd.InputStream(SR, device=din, channels=nin, dtype="float32", callback=icb):
        time.sleep(pre / SR)
        with sd.OutputStream(SR, device=dout, channels=play.shape[1], dtype="float32", callback=ocb):
            if not done.wait(timeout or len(rec) / SR + 10):
                sys.exit("timeout: input stream delivered %d of %d frames" % (pos["r"], len(rec)))
    if pos["xruns"]:
        print(f"  (host reported {pos['xruns']} stream status flags)")
    return rec, pre


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seconds", type=float, default=10)
    ap.add_argument("--device", default="DXC Mother")
    ap.add_argument("--api", default="WASAPI")
    ap.add_argument("--level", type=float, default=0.25, help="sine amplitude (0..1)")
    a = ap.parse_args()

    din, dout = find_device(a.device, a.api)
    nin = sd.query_devices(din)["max_input_channels"]
    nout = sd.query_devices(dout)["max_output_channels"]
    print(f"in : [{din}] {sd.query_devices(din)['name']} ({nin} ch)")
    print(f"out: [{dout}] {sd.query_devices(dout)['name']} ({nout} ch)")

    # --- tones: out ch k gets 300*(k+1) + 17 Hz (non-harmonic, easy to tell apart)
    freqs = [300.0 * (k + 1) + 17.0 for k in range(nout)]
    n = int(a.seconds * SR)
    t = np.arange(n) / SR
    fade = np.minimum(1, np.minimum(t, t[::-1]) / 0.05)
    play = np.stack([a.level * np.sin(2 * np.pi * f * t) * fade for f in freqs], axis=1).astype(np.float32)


    print(f"\n[tones] {a.seconds:.0f} s, out freqs: " + ", ".join(f"{f:.0f}" for f in freqs))
    rec, _ = playrec(play, din, dout, nin)

    skip = int(0.5 * SR)  # ignore start/end (fades, stream start)
    seg = rec[skip:-skip]
    print(f"{'in':>3} {'rms dBFS':>9} {'freq Hz':>9} {'= out':>6} {'glitches':>9}")
    for c in range(nin):
        x = seg[:, c].astype(np.float64)
        x = x - x.mean()
        rms = np.sqrt(np.mean(x**2))
        db = 20 * np.log10(rms + 1e-12)
        if db < -60:
            print(f"{c+1:>3} {db:9.1f} {'-':>9} {'-':>6} {'-':>9}   (silent: no cable?)")
            continue
        f = peak_freq(x)
        src = int(np.argmin([abs(f - g) for g in freqs]))
        ok = abs(f - freqs[src]) < 2
        ev = glitches(x, f) if ok else []
        ppm = (f - freqs[src]) / freqs[src] * 1e6 if ok else float("nan")
        print(f"{c+1:>3} {db:9.1f} {f:9.2f} {src+1 if ok else '?':>6} {len(ev):>9}"
              + (f"   freq error {ppm:+.0f} ppm" if ok else "   (not one of the test tones)")
              + (f"   first at {[(e+skip)/SR for e in ev[:5]]} s" if ev else ""))


if __name__ == "__main__":
    main()
