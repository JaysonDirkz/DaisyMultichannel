// DXC Mother as a class-compliant USB audio interface (UAC1, 48 kHz / 16 bit).
// Default: 6 in (DXC Mother inputs 1-6) / 4 out (DXC Mother outputs 1-4); see kOutMap / kInMap and
// uac::kOutCh / kInCh.
//
// LED: fast blink (4 Hz) = waiting for USB / clock not locked yet, slow blink (1 Hz) = locked to the host,
//      mostly on with a short dip = host is streaming audio.
#include "daisy_dxc_mother.h"

#include "clock_lock.h"
#include "usb_audio.h"

using namespace daisy;

static constexpr size_t BS = 48; // 1 ms, same period as a USB frame

DaisyDxcMother hw;

// Audio callback channel indices: 0-1 = Seed's onboard codec, 2-9 = DXC Mother channels 1-8.
static const uint8_t kOutMap[uac::kOutCh] = {2, 3, 4, 5}; // USB playback ch n  -> output index
static const uint8_t kInMap[uac::kInCh]   = {2, 3, 4, 5, 6, 7}; // input index -> USB record ch n

static int16_t usb_out[BS * uac::kOutCh];
static int16_t usb_in[BS * uac::kInCh];

static inline int16_t ToS16(float x) { return (int16_t)__SSAT((int32_t)(x * 32768.f), 16); }

static void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size)
{
    clock_lock::OnAudioBlock(size);

    const size_t nch = hw.seed.audio_handle.GetChannels();
    for(size_t c = 0; c < nch; c++)
        for(size_t i = 0; i < size; i++)
            out[c][i] = 0.f;

    if(size > BS)
        return; // not expected; buffers are sized for BS

    // Host -> outputs. Silence while the host isn't playing (the FIFO just runs empty).
    uac::out_fifo.Read(usb_out, size, uac::kFifoTarget, uac::kFifoHigh);
    for(size_t c = 0; c < uac::kOutCh; c++)
    {
        if(kOutMap[c] >= nch)
            continue;
        float *o = out[kOutMap[c]];
        for(size_t i = 0; i < size; i++)
            o[i] = usb_out[i * uac::kOutCh + c] * (1.f / 32768.f);
    }

    // Inputs -> host.
    for(size_t c = 0; c < uac::kInCh; c++)
    {
        const float *x = kInMap[c] < nch ? in[kInMap[c]] : nullptr;
        for(size_t i = 0; i < size; i++)
            usb_in[i * uac::kInCh + c] = x ? ToS16(x[i]) : 0;
    }
    uac::in_fifo.Write(usb_in, size);
}

int main(void)
{
    hw.Init();                 // Seed + DXC Mother codecs, SAI2 8-ch TDM, block size 48
    hw.SetAudioBlockSize(BS);
    clock_lock::Init(BS);      // PLL3 -> exactly 49.152 MHz, fractional mode
    uac::sof_hook = clock_lock::OnSof;

    hw.StartAudio(AudioCallback); // also finishes the ADC setup (needs running clocks)
    uac::Init();

    uint32_t last = System::GetNow();
    uint32_t phase = 0;
    while(1)
    {
        uint32_t now = System::GetNow();
        if(now - last >= 25)
        {
            last = now;
            phase = (phase + 1) % 40; // 1 s cycle in 25 ms steps
            bool led;
            if(uac::OutStreaming() || uac::InStreaming())
                led = phase != 0;                  // on, short dip every second
            else if(clock_lock::GetStatus().locked)
                led = phase < 20;                  // 1 Hz
            else
                led = (phase % 10) < 5;            // 4 Hz
            hw.seed.SetLed(led);
        }
        if(uac::DebugRequested())
            uac::DebugReenumerate();
        if(uac::BootloaderRequested())
            System::ResetToBootloader(System::BootloaderMode::STM);
    }
}
