// USB Audio Class 1.0 device (class compliant, no driver needed) on the Daisy Seed's micro-USB port (USB_OTG_FS).
//
// - 48 kHz, 16 bit, isochronous, *synchronous* endpoints: the audio clock (PLL3) is locked to the USB SOF
//   (see clock_lock.*), so the host always sends/receives exactly 48 frames per 1 ms frame.
// - USB Full-Speed limits periodic traffic. Measured on Windows behind a hub: 6 in / 4 out (960 bytes/ms) works;
//   6 in / 6 out (1152 bytes/ms) only when playback is opened before recording (bandwidth scheduling).
//   Odd channel counts (no standard speaker layout) fail in Windows shared mode.
//
// Threading: everything in usb_audio.cpp runs in the USB interrupt, except the two Fifo ends used by the
// audio callback (OutFifo::Read, InFifo::Write). Both interrupts have priority 0, so they never preempt
// each other, but the FIFOs are single-producer/single-consumer anyway.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace uac
{
constexpr uint32_t kSampleRate  = 48000;
constexpr uint32_t kFramesPerMs = kSampleRate / 1000; // 48

// Channel counts. Change here (and kOutMap/kInMap in main.cpp); the descriptors follow. See the limits above.
constexpr uint32_t kOutCh = 4; // host -> device (playback, "Luidsprekers")
constexpr uint32_t kInCh  = 6; // device -> host (recording, "Lijn" = line in)
static_assert(kOutCh + kInCh <= 12, "too many channels for USB Full-Speed at 48 kHz / 16 bit");
static_assert(kOutCh >= 1 && kInCh >= 1, "need at least one channel each way");

constexpr uint32_t kOutPacket = kFramesPerMs * kOutCh * 2; // bytes per 1 ms
constexpr uint32_t kInPacket  = kFramesPerMs * kInCh * 2;

// Lock-free ring of int16 frames. w/r are free-running frame counters; only the producer moves w,
// only the consumer moves r.
template <size_t CH, size_t N>
struct Fifo
{
    static_assert((N & (N - 1)) == 0, "N must be a power of 2");
    int16_t           buf[N][CH];
    volatile uint32_t w = 0, r = 0;

    uint32_t Fill() const { return w - r; }

    // Producer. Drops the frames that don't fit.
    void Write(const int16_t *src, size_t frames)
    {
        uint32_t wi = w, room = N - (wi - r);
        if(frames > room)
            frames = room;
        for(size_t i = 0; i < frames; i++)
            memcpy(buf[(wi + i) & (N - 1)], src + i * CH, CH * sizeof(int16_t));
        __asm volatile("dmb" ::: "memory");
        w = wi + frames;
    }

    // Consumer. Keeps the fill around `target` frames: on under- or overrun it re-centres (one glitch) and,
    // on underrun, returns false with silence in dst.
    bool Read(int16_t *dst, size_t frames, uint32_t target, uint32_t high)
    {
        uint32_t wi = w, ri = r, fill = wi - ri;
        if(fill > high)
        {
            ri   = wi - target; // too much buffered: skip ahead
            fill = target;
        }
        if(fill < frames)
        {
            memset(dst, 0, frames * CH * sizeof(int16_t));
            if(wi >= target)
                r = wi - target; // wait until `target` frames are buffered again
            underruns++;
            return false;
        }
        for(size_t i = 0; i < frames; i++)
            memcpy(dst + i * CH, buf[(ri + i) & (N - 1)], CH * sizeof(int16_t));
        __asm volatile("dmb" ::: "memory");
        r = ri + frames;
        return true;
    }

    // Consumer: drop everything that's buffered except `target` frames.
    void Recenter(uint32_t target)
    {
        uint32_t wi = w;
        if(wi - r > target)
            r = wi - target;
    }

    volatile uint32_t underruns = 0;
};

constexpr size_t   kFifoFrames  = 512;
constexpr uint32_t kFifoTarget  = 112; // frames buffered (≈2.3 ms) besides the packet/block being moved
constexpr uint32_t kFifoHigh    = 240; // above this: re-centre

extern Fifo<kOutCh, kFifoFrames> out_fifo; // USB -> audio callback
extern Fifo<kInCh, kFifoFrames>  in_fifo;  // audio callback -> USB

// Start the USB device (call after the audio clock is set up).
void Init();

bool OutStreaming(); // host has the playback interface open
bool InStreaming();  // host has the record interface open

// Magic pattern on playback channels 1+2 that requests a reboot into DFU (see usb_audio.cpp, tools/dfu_reset.py).
// Every sample of channel 1 = kMagic1 and of channel 2 = kMagic2 (if present) for 50 ms.
constexpr int16_t kMagic1 = 0x5A3C, kMagic2 = -0x2B71;
// kMagic1 on ch 1 + kMagicDebug on ch 2 for 50 ms: re-enumerate with debug counters in the serial number.
constexpr int16_t kMagicDebug = 0x1D2E;
bool DebugRequested();
void DebugReenumerate(); // main loop only
bool BootloaderRequested();

// Called on every USB SOF (1 kHz) with the 11-bit frame number. Set before Init().
extern void (*sof_hook)(uint32_t frame_number);

} // namespace uac
