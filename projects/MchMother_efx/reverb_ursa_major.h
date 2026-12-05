#ifndef reverb_ursa_major_h
#define reverb_ursa_major_h

#include "daisysp.h"

using namespace daisysp;

template <size_t VERB_SIZE, size_t LFO_AMOUNT>
struct ReverbUrsaMajor {
    float audio_output;

    DcBlock dc_block_fb;
    DelayLine <float, VERB_SIZE> verb_line;
    Oscillator lfo[LFO_AMOUNT];

    ReverbUrsaMajor(){}
    ~ReverbUrsaMajor(){}

    void Init(float samplerate) {
        audio_output = 0.f;

        // dc_block_fb.Init(samplerate);
        verb_line.Init();

        for ( uint8_t i = 0; i < LFO_AMOUNT; i++ ) {
            lfo[i].Init(samplerate);
            lfo[i].SetFreq(0.005f / ((i + 1) * 0.4f)); //randomiseer deze frequentie.
            lfo[i].SetAmp(1); // dit ook randomiseren/lfo
            lfo[i].SetWaveform(lfo[i].WAVE_SIN); //gebruik ramps. (versnellende delay == opgaande pitch)
            lfo[i].PhaseAdd(1.0f / ( i + 1 ));
        }
    }

    float GetOutput() {
        return audio_output;
    }

    // float Process(float audio_input, float feedback_amount) {
    float Process(float audio_input) {
        // calc verb.
		float verb_out = 0.0f;
        for ( uint8_t a = 0; a < LFO_AMOUNT; a++ ) {
            float lfo_val = fabs(lfo[a].Process()) + 0.001;
            float verb_time = (VERB_SIZE * lfo_val) / (a + 1);
            verb_line.SetDelay(verb_time);
			verb_out += verb_line.Read();
			// lfo[14-i].SetFreq(lfo_val * 0.005 / ((i + 1) * 0.4f));
			// lfo[(10+i)%14].SetAmp(lfo_val);
        }

		// verb_line.Write(audio_input + dc_block_fb.Process(audio_output * feedback_amount));
		verb_line.Write(audio_input);

        audio_output = verb_out;
        return GetOutput();
    }
};

#endif