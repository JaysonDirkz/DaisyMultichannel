// #include "daisy_seed.h"
// #include "daisy_dxc_mother.h"
// #include "daisy_ak5554_ak4438.h"
#include "daisy_ak5554_ak4454.h"
// #include "daisy_ak5554_ak4454_i2s.h"
#include "daisysp.h"

#define SAI_SR  SaiHandle::Config::SampleRate::SAI_48KHZ
#define SR      48000
#define FSR     48000.f

using namespace daisy;
using namespace daisysp;

// DaisySeed hw;
// DaisyDxcMother hw;
// DaisyAk5554Ak4438 hw;
DaisyAk5554Ak4454 hw;
// DaisyAk5554Ak4454_i2s hw;

Oscillator osc;

void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size)
{
    const size_t chan_amt = hw.seed.audio_handle.GetChannels();
    // float mixOut = 0.f;

	for (size_t sample = 0; sample < size; sample++)
	{
        // float oscOut = osc.Process();

        for (size_t chan = 0; chan<chan_amt; ++chan) {
            out[chan][sample] = in[chan][sample];
            // out[chan][sample] = oscOut / chan;
        }

        // out[0][sample] = in[0][sample];
        // out[1][sample] = in[1][sample];
        // out[2][sample] = in[2][sample];
        // out[3][sample] = in[3][sample];
        // out[4][sample] = in[4][sample];
        // out[5][sample] = in[5][sample];

        // out[2][sample] = oscOut * 0.25f;
	}
}

void led_process() {
    static auto t_0 = System::GetNow();
    auto t_now = System::GetNow();
    uint32_t t_diff = t_now - t_0;

    static bool toggle = 1;
    if ( t_diff > 500 ) {
        t_0 = t_now;
        hw.seed.SetLed(toggle);
        toggle = ! toggle;
    }
}

int main(void)
{
	hw.Init(); //this inits seed
    bool wait_until_serial_monitor_connect = false;
    hw.seed.StartLog(wait_until_serial_monitor_connect);

    osc.Init(48000.f);
    osc.SetAmp(1.f);
    osc.SetFreq(500.f);

    hw.SetAudioBlockSize(48); // number of samples handled per callback
    hw.SetAudioSampleRate(SAI_SR);
    hw.StartAudio(AudioCallback);

	while(1) {
        led_process();
    }
}