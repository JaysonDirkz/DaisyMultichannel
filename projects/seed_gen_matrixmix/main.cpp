// #include "daisy_seed.h"
#include "daisy_dxc_mother.h"
// #include "daisy_ak5554_ak4438.h"
// #include "daisy_ak5554_ak4454.h"
#include "daisysp.h"

#include "CommonTables/CommonTables.c"
#include "FastMathFunctions/FastMathFunctions.c"
#include "genlib.cpp"
#include "gen_func.cpp"
#include "gen_func.h"
// #define GENLIB_USE_FLOAT32

#define SAI_SR  SaiHandle::Config::SampleRate::SAI_48KHZ
#define SR      48000
#define FSR     48000.f
#define BS      48

using namespace daisy;
using namespace daisysp;

// DaisySeed hw;
DaisyDxcMother hw;
// DaisyAk5554Ak4438 hw;
// DaisyAk5554Ak4454 hw;

// Oscillator osc;

CommonState* gen_func_ptr;

void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size)
{
    gen_func::perform(gen_func_ptr, (t_sample **)in, gen_func::num_inputs(), (t_sample **)out, gen_func::num_outputs(), size);

    // const size_t chan_amt = hw.seed.audio_handle.GetChannels();
    // float mixOut = 0.f;

	// for (size_t sample = 0; sample < size; sample++)
	// {
    //     float oscOut = osc.Process();

    //     for (size_t chan = 0; chan<chan_amt; ++chan) {
    //         out[chan][sample] = in[chan][sample];
    //         // out[chan][sample] = oscOut / chan;
    //     }

    //     // out[2][sample] = oscOut * 0.25f;
	// }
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

    gen_func_ptr = (CommonState *)gen_func::create(FSR, 48.);
    gen_func::reset(gen_func_ptr);

    hw.SetAudioBlockSize(BS); // number of samples handled per callback
    hw.SetAudioSampleRate(SAI_SR);
    hw.StartAudio(AudioCallback);

	while(1) {
        led_process();
    }

    gen_func::destroy(gen_func_ptr);
}