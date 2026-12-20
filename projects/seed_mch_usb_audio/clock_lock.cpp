#include "clock_lock.h"

#include "stm32h7xx_hal.h"

namespace clock_lock
{
namespace
{
// HSE 16 MHz / M 6 = 2.6667 MHz; x (N + FRACN/8192); / P 16 = SAI MCLK (256 x 48 kHz x 4 = 49.152 MHz).
// 49.152 MHz * 16 * 6 / 16 MHz = 294.912 -> N = 294, FRACN = 0.912 * 8192 = 7471.
constexpr uint32_t kN          = 294;
constexpr int32_t  kFracCenter = 7471;
constexpr float    kPpmPerLsb  = 1e6f / (8192.f * 294.912f); // ≈ 0.414 ppm

// PI loop on the phase error e (frames). The error drifts at 0.048 frames/s per ppm, so with
// Kp, Ki below the loop has ≈0.2 Hz bandwidth and ζ ≈ 0.7.
constexpr float kKp      = 36.f;   // ppm per frame
constexpr float kKi      = 33.f;   // ppm per frame-second
constexpr float kDt      = 0.001f; // SOF period
constexpr float kMaxPpm  = 290.f;  // FRACN range above the centre is only ≈ +298 ppm
constexpr float kRelock  = 200.f;  // frames: start over beyond this

volatile uint32_t audio_frames = 0; // frames processed by the audio callback
volatile uint32_t audio_ts     = 0; // DWT cycle count at the last callback
size_t            block        = 48;

bool     have_ref = false;
uint32_t last_fn = 0, last_sof_ts = 0;
uint32_t usb_frames = 0; // in 1 ms frames
uint32_t offset_i = 0;     // phase reference: integer and fractional frames
float    offset_f = 0, integ = 0, err = 0, ppm = 0;
uint32_t fracn = kFracCenter, relocks = 0, good = 0;

void WriteFracn(uint32_t f)
{
    RCC->PLLCFGR &= ~RCC_PLLCFGR_PLL3FRACEN;
    RCC->PLL3FRACR = (f << RCC_PLL3FRACR_FRACN3_Pos) & RCC_PLL3FRACR_FRACN3_Msk;
    RCC->PLLCFGR |= RCC_PLLCFGR_PLL3FRACEN; // latched on the 0 -> 1 edge
}
} // namespace

void Init(size_t block_size)
{
    block = block_size;

    // Cycle counter for sub-block timing.
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR = 0xC5ACCE55; // unlock (needed on Cortex-M7)
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    // N can only change with the PLL off. Nothing uses PLL3 yet (audio not started).
    RCC->CR &= ~RCC_CR_PLL3ON;
    while(RCC->CR & RCC_CR_PLL3RDY) {}
    RCC->PLL3DIVR = (RCC->PLL3DIVR & ~RCC_PLL3DIVR_N3) | ((kN - 1) << RCC_PLL3DIVR_N3_Pos);
    WriteFracn(kFracCenter);
    RCC->CR |= RCC_CR_PLL3ON;
    while(!(RCC->CR & RCC_CR_PLL3RDY)) {}
}

void OnAudioBlock(size_t frames)
{
    audio_frames += frames;
    audio_ts = DWT->CYCCNT;
}

void OnSof(uint32_t fn)
{
    const uint32_t now = DWT->CYCCNT;
    const uint32_t cyc_per_ms = SystemCoreClock / 1000;

    // Audio position right now, interpolated inside the current block.
    uint32_t af = audio_frames, ats = audio_ts;
    float    frac = (float)(now - ats) * (48000.f / (float)SystemCoreClock);
    if(frac > (float)block)
        frac = (float)block;

    // USB position, from the frame number (survives missed SOF interrupts). A gap > 4 ms (suspend,
    // replug) or the very first SOF: take a new phase reference but keep the frequency trim.
    if(!have_ref || (now - last_sof_ts) > 4 * cyc_per_ms)
    {
        have_ref   = true;
        usb_frames = 0;
        offset_i   = af;
        offset_f   = frac;
        last_fn    = fn;
        last_sof_ts = now;
        good = 0;
        relocks++;
        return;
    }
    usb_frames += (fn - last_fn) & 0x7FF;
    last_fn     = fn;
    last_sof_ts = now;

    // Error in frames; integer part via wrapping arithmetic so the counters may overflow.
    int32_t d = (int32_t)(af - usb_frames * 48u - offset_i);
    err       = (float)d + frac - offset_f;

    if(err > kRelock || err < -kRelock)
    {
        have_ref = false;
        return;
    }

    // err > 0: audio is ahead -> slow PLL3 down.
    integ -= kKi * err * kDt;
    if(integ > kMaxPpm)
        integ = kMaxPpm;
    if(integ < -kMaxPpm)
        integ = -kMaxPpm;
    ppm = integ - kKp * err;
    if(ppm > kMaxPpm)
        ppm = kMaxPpm;
    if(ppm < -kMaxPpm)
        ppm = -kMaxPpm;

    int32_t f = kFracCenter + (int32_t)(ppm / kPpmPerLsb + (ppm >= 0 ? 0.5f : -0.5f));
    if(f < 0)
        f = 0;
    if(f > 8191)
        f = 8191;
    if((uint32_t)f != fracn)
    {
        fracn = (uint32_t)f;
        WriteFracn(fracn);
    }

    if(err < 2.f && err > -2.f)
    {
        if(good < 100000)
            good++;
    }
    else
        good = 0;
}

Status GetStatus()
{
    return Status{good > 2000, err, ppm, fracn, relocks};
}
} // namespace clock_lock
