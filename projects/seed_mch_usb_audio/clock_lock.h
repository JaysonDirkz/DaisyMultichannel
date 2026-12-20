// Locks the audio clock (PLL3 -> SAI1 + SAI2 -> all codecs) to the USB host's 1 kHz SOF by trimming PLL3's
// fractional divider. Then the USB endpoints can be "synchronous": exactly 48 frames per USB frame, no
// feedback endpoint and no resampling.
//
// Side effect: the sample rate becomes exactly 48000 Hz. libDaisy's default PLL3 setting gives 48014 Hz.
#pragma once
#include <cstddef>
#include <cstdint>

namespace clock_lock
{
// Call after DaisySeed::Init() (which sets PLL3 up) and before audio starts: sets PLL3 to 49.152 MHz
// in fractional mode.
void Init(size_t block_size);

// From the audio callback, once per block.
void OnAudioBlock(size_t frames);

// From the USB SOF interrupt, with the 11-bit frame number.
void OnSof(uint32_t frame_number);

struct Status
{
    bool     locked;     // |phase error| small for a while
    float    error;      // frames (audio position - USB position - offset)
    float    ppm;        // current trim relative to nominal 49.152 MHz
    uint32_t fracn;      // PLL3 FRACN register value
    uint32_t relocks;    // times the phase reference was reset
};
Status GetStatus();
} // namespace clock_lock
