#include "daisy_seed.h"
#include "daisysp.h"

using namespace daisy;
using namespace daisysp;

DaisySeed hw;
               
Oscillator osc;

void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size)
{
    const size_t chan_amt = hw.audio_handle.GetChannels();

	for (size_t i = 0; i < size; i++)
	{
        float oscOut = osc.Process();

        for (size_t c = 0; c<chan_amt; ++c)
            out[c][i] = in[c][i];

        out[8][i] = oscOut;
        out[9][i] = oscOut * 0.5f;
	}
}

int main(void)
{
    osc.Init(48000.f);
    osc.SetAmp(1.f);
    osc.SetFreq(500.f);
	/**
     * Config External Codec.
     * All of these variable members must be initialized, otherwise they are undefined.
     *  */
    SaiHandle::Config sai_2_config;
    sai_2_config.periph          = SaiHandle::Config::Peripheral::SAI_2;
    sai_2_config.sr              = SaiHandle::Config::SampleRate::SAI_48KHZ;
    sai_2_config.bit_depth       = SaiHandle::Config::BitDepth::SAI_24BIT;
    sai_2_config.channel_amount  = SaiHandle::Config::ChannelAmount::CH_AMT_8;

    // PCM1861_1681 board van Daniel
    sai_2_config.a_dir           = SaiHandle::Config::Direction::TRANSMIT;
    sai_2_config.b_dir           = SaiHandle::Config::Direction::RECEIVE;

    sai_2_config.a_protocol      = SaiHandle::Config::Protocol::TDM_ACTIVE_HIGH_I2S;
    sai_2_config.b_protocol      = SaiHandle::Config::Protocol::TDM_ACTIVE_HIGH_I2S;

    sai_2_config.pin_config.fs   = seed::D27;
    sai_2_config.pin_config.mclk = seed::D24;
    sai_2_config.pin_config.sck  = seed::D28;
    sai_2_config.pin_config.sa   = seed::D26;
    sai_2_config.pin_config.sb   = seed::D25;

	hw.Init(); //this inits without the external audio interface
	hw.InitExternal(sai_2_config); // this inits the external audio interface
	hw.SetAudioBlockSize(48); // number of samples handled per callback
	hw.SetAudioSampleRate(sai_2_config.sr);
	hw.StartAudio(AudioCallback);

	while(1) {
        hw.SetLed(1);
        System::Delay(500);
        hw.SetLed(0);
        System::Delay(500);
    }
}