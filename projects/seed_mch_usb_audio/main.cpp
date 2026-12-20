// DXC Mother as a class-compliant USB audio interface (UAC1, 48 kHz / 16 bit), using libDaisy's UsbAudio.
// Default layout: 6 in (DXC Mother inputs 1-6) / 4 out (DXC Mother outputs 1-4). USB channel n maps to DXC
// channel n; the layout can change at run time (UsbAudio::SetLayout).
//
// LED: fast blink (4 Hz) = waiting for USB / clock not locked yet, slow blink (1 Hz) = locked to the host,
//      mostly on with a short dip = host is streaming audio.
#include "daisy_dxc_mother.h"

using namespace daisy;

static constexpr size_t BS = 48; // 1 ms, same period as a USB frame

// Audio callback channel indices: 0-1 = Seed's onboard codec, 2-9 = DXC Mother channels 1-8.
static constexpr size_t kDxcFirst = 2;
static constexpr size_t kDxcCount = 8;

DaisyDxcMother hw;
UsbAudio       usb_audio;

static void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size)
{
    usb_audio.OnAudioBlock(size);

    const size_t nch = hw.seed.audio_handle.GetChannels();
    for(size_t c = 0; c < nch; c++)
        for(size_t i = 0; i < size; i++)
            out[c][i] = 0.f;

    // USB channel n <-> DXC channel n (nullptr: that channel doesn't exist on this board)
    float*       dst[UsbAudio::kMaxChannels];
    const float* src[UsbAudio::kMaxChannels];
    for(size_t c = 0; c < UsbAudio::kMaxChannels; c++)
    {
        const size_t idx = kDxcFirst + c;
        const bool   ok  = c < kDxcCount && idx < nch;
        dst[c]           = ok ? out[idx] : nullptr;
        src[c]           = ok ? in[idx] : nullptr;
    }
    usb_audio.ReadPlayback(dst, size); // silence while the host isn't playing
    usb_audio.WriteRecord(src, size);
}

int main(void)
{
    hw.Init();                 // Seed + DXC Mother codecs, SAI2 8-ch TDM
    hw.SetAudioBlockSize(BS);

    UsbAudio::Config cfg;
    cfg.out_channels = 4;
    cfg.in_channels  = 6;
    cfg.manufacturer = "Electro-Smith / PlanPlan";
    cfg.product      = "DXC Mother USB Audio";
    usb_audio.Init(cfg);          // before StartAudio: PLL3 -> exactly 49.152 MHz, locked to USB

    hw.StartAudio(AudioCallback); // also finishes the ADC setup (needs running clocks)
    usb_audio.Start();

    uint32_t last  = System::GetNow();
    uint32_t phase = 0;
    while(1)
    {
        uint32_t now = System::GetNow();
        if(now - last >= 25)
        {
            last  = now;
            phase = (phase + 1) % 40; // 1 s cycle in 25 ms steps
            bool led;
            if(usb_audio.OutStreaming() || usb_audio.InStreaming())
                led = phase != 0;                    // on, short dip every second
            else if(usb_audio.GetClockStatus().locked)
                led = phase < 20;                    // 1 Hz
            else
                led = (phase % 10) < 5;              // 4 Hz
            hw.seed.SetLed(led);
        }
        if(usb_audio.BootloaderRequested())
            System::ResetToBootloader(System::BootloaderMode::STM);
    }
}
