#include "daisy_dxc_mother.h"
#include "daisysp.h"

#include "Midi.h"
#include "JasonDSP.h"

#define SAI_SR  SaiHandle::Config::SampleRate::SAI_48KHZ
#define SR      48000
#define FSR     48000.f
#define BS      48

using namespace daisy;
using namespace daisysp;

DaisyDxcMother hw;
Midi midi_simple;

float controls[128];
bool buttons[128];
bool leds[8];

#define MAX_DELAY static_cast<size_t>(48000 * 0.75f)
#define VERB_SIZE static_cast<size_t>(48000 * 2.2f)

static DSY_SDRAM_BSS DelayLine <float, MAX_DELAY> delay;
// static DSY_SDRAM_BSS ReverbUrsaMajor <VERB_SIZE, 15> reverb_ursa_major;

PulseDelay <uint32_t> gate;
DcBlock delay_input_mix_dc_block;
static PitchShifter shimmer;

enum class Controls: size_t {
    WET_DRY,
    DELAY_TIME,
    DELAY_FB,
    VERB_FB,
    SHIMMER_FB,
    SHIMMER_PITCH,
    AMOUNT,
};

float controls_mapped[(size_t)Controls::AMOUNT];
Slide controls_smoothing[(size_t)Controls::AMOUNT];

void init_control() {
    memset(controls,            0, sizeof(controls));
    memset(buttons,             0, sizeof(buttons));
    memset(leds,                0, sizeof(leds));
    memset(controls_mapped,     0, sizeof(controls_mapped));
}

void init_audio_objects() {
    delay.Init();
    delay.SetDelay(MAX_DELAY * 0.5f);
    delay_input_mix_dc_block.Init(FSR);

    shimmer.Init(SR);

    for (size_t i = 0; i < (size_t)Controls::AMOUNT; ++i) {
        controls_smoothing[i].init(20, 20, FSR);
    }

    // reverb_ursa_major.Init(SR);
}

void control_process() {
    static auto t_0 = System::GetNow();
    auto t_now = System::GetNow();
    uint32_t t_diff = t_now - t_0;

    if ( t_diff > 0 ) {
        t_0 = t_now;
        
        for ( size_t i = 0; i < (size_t)Controls::AMOUNT; ++i ) {
            controls_mapped[i] = controls[i];
        }

        controls_mapped[(size_t)Controls::DELAY_TIME] = fmap(controls[(size_t)Controls::DELAY_TIME], 480.f, MAX_DELAY, Mapping::EXP);
    }
}

void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size)
{
    // const size_t chan_amt = hw.audio_handle.GetChannels();
    // float mixOut = 0.f;

	for (size_t sample = 0; sample < size; sample++)
	{
        // for (size_t i = 0; i < (size_t)Controls::AMOUNT; ++i) {
        //     controls_smoothing[i](controls_mapped[i]);
        // }

        
        // for (size_t chan = 0; chan<chan_amt; ++chan) {
        //     out[chan][sample] = in[chan][sample];
        // }
        
        // delay.SetDelay(controls_smoothing[(size_t)Controls::DELAY_TIME].out);
        // float in_LR = in[0][sample] + in[1][sample];
        // static float delay_output;
        // delay_output = delay.Read();

        // reverb_ursa_major.Process(delay_output);

        // shimmer.SetTransposition(controls_smoothing[(size_t)Controls::SHIMMER_PITCH].out * 24.f - 12.f);
		// float shimmer_out = shimmer.Process(delay_output);

        // float delay_input_mix =
        //     in_LR
        //     + delay_output                  * controls_smoothing[(size_t)Controls::DELAY_FB].out
        //     + reverb_ursa_major.GetOutput() * controls_smoothing[(size_t)Controls::VERB_FB].out     * 0.25f
        //     + shimmer_out                   * controls_smoothing[(size_t)Controls::SHIMMER_FB].out  * 0.75f
        // ;
        // delay.Write(
        //     daisysp::soft_saturate(
        //         delay_input_mix_dc_block.Process(delay_input_mix),
        //         0.9f
        //     )
        // );

        // out[0][sample] =
        //     in_LR           * daisysp::fclamp(2.f - controls_smoothing[(size_t)Controls::WET_DRY].out * 2.f, 0.f, 1.f)
        //     + delay_output  * daisysp::fclamp(controls_smoothing[(size_t)Controls::WET_DRY].out * 2.f, 0.f, 1.f)
        // ;
	}
}

void midi_handle(Midi::RxResult rx_result) {
    static Change <Midi::RxResult> rx_result_change(Midi::RxResult::OK);
    // if (rx_result_change(rx_result)) {
    //     switch (rx_result) {
    //     case Midi::RxResult::BUSY:
    //         hw.PrintLine("rx bezig");
    //         break;
    //     case Midi::RxResult::OK:
    //         hw.PrintLine("rx klaar");
    //         break;
    //     case Midi::RxResult::NO_DATA:
    //         hw.PrintLine("rx geen data");
    //         break;
    //     case Midi::RxResult::SYS_EX_TOO_LONG:
    //         hw.PrintLine("rx sys ex te lang");
    //         break;
    //     case Midi::RxResult::BUFFER_END:
    //         hw.PrintLine("rx einde van buffer");
    //         break;
    //     default: break;
    //     }
    // }

    if ( rx_result == Midi::RxResult::OK) {
        Midi::Received mess = midi_simple.received;
        // hw.PrintLine("type: %d, chan: %d, data_1: %d, data_2: %d", mess.type, mess.channel, mess.data_1, mess.data_2);

        switch (mess.type) {
        case Midi::Type::NoteOff:
        case Midi::Type::NoteOn: {
            buttons[mess.data_1] = mess.data_2 > 0;
            // hw.PrintLine("b %d, v %d", mess.data_1, buttons[mess.data_1]);
            // uint8_t sysEx[7] = {0xF0, 'L', 'E', 'D', mess.data_1, mess.data_2 > 0, 0xF7};
            // midi_simple.sendSysEx(sysEx, sizeof(sysEx));
        }   break;
        case Midi::Type::ControlChange: {
            static uint16_t nums[128];
            static uint16_t lastnum = 0;
            static uint16_t nrpn = 0;
            static bool     nrpn_busy = false;

            const uint16_t num = mess.data_1;
            nums[num] = mess.data_2;

            if (                        num == 98 && lastnum == 99 ) {
                nrpn = (nums[99] << 7) | (nums[98]);
                nrpn_busy = true;
            } else if ( nrpn_busy &&    num == 6 && lastnum == 98) {
                // nrpn_busy wordt hier niet op false gezet.
            } else {
                if (    nrpn_busy &&    num == 38 && lastnum == 6 ) {
                    const uint16_t nrpn_data = (nums[6] << 7) | (nums[38]);
                    if (nrpn < sizeof(controls) / sizeof(controls[0]))
                        controls[nrpn] = nrpn_data / 16383.f;
                }
                
                nrpn_busy = false;
            }

            lastnum = num;
        }   break;
        case Midi::Type::SysExStart:
            if (
                mess.data[1] == 'c'
            &&  mess.data[2] == 't'
            &&  mess.data[3] == 'r'
            ) {
                uint8_t num = mess.data[4];
                uint16_t msb = mess.data[5];
                uint16_t lsb = mess.data[6];

                hw.seed.PrintLine("num: %d, msb: %d, lsb: %d", num, msb, lsb);

                if (num < 32)
                    controls[num]       = (float)((msb << 7) | (lsb)) / 16383.f;
            }
            break;
        default:
            break;
        }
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

static void rx_idle_callback(
    uint8_t* data,
    size_t length,
    void* void_ring_rx,
    UartHandler::Result result
) {
    if (result == UartHandler::Result::OK ) {
        auto* ring_rx = static_cast<Midi::RingBuffer_t*> (void_ring_rx);
        ring_rx->Overwrite(data, length);

        // hw.PrintLine("c ok");
    } else {
        // hw.PrintLine("c er");
    }
}

int main(void)
{
    init_control();

	hw.Init(); //this inits seed
    bool wait_until_serial_monitor_connect = false;
    hw.seed.StartLog(wait_until_serial_monitor_connect);

    init_audio_objects();

    // midi init
    Midi::Config midi_config;
    midi_config.periph = Midi::Config::Peripheral::UART_5;
    midi_config.tx = seed::D6;
    midi_config.rx = seed::D5;
    Midi::InitResult midi_init_result = midi_simple.Init(midi_config, rx_idle_callback);

	hw.SetAudioBlockSize(BS); // number of samples handled per callback
	hw.SetAudioSampleRate(SAI_SR);
	hw.StartAudio(AudioCallback);

    
    switch (midi_init_result) {
        case Midi::InitResult::OK: {
            hw.seed.PrintLine("midi initialized");
            uint8_t DXCinit[] = {0xF0, 'D', 'X', 'C', 'i', 'n', 'i', 't', 0xF7};
            midi_simple.sendSysEx(DXCinit, sizeof(DXCinit));
        }    break;
        case Midi::InitResult::ERROR:
            hw.seed.PrintLine("midi init ERROR");
            break;
        default:
            break;
    }

	while(1) {
        // System::Delay(100);
        Midi::RxResult rx_result = midi_simple.process();
        // toch wel rx ook gaan ringbufferen:
        //  als volgt:
        //      - in while loop schrijf zolang er data binnenkomt naar de ringbuffer.
        //      - geen data na 1 ms? verwerk dan de midi ()
        //      - return uit while loop als: geen rx byte && ringbuffer empty

        // Midi::RxResult rx_result = midi_simple.read();
        midi_handle(rx_result);

        // UartTxFifo::Result tx_result = midi_simple.tx.write();
        // static Change <UartTxFifo::Result> tx_result_change(UartTxFifo::Result::FINISHED);


        // if ( tx_result_change(tx_result) ) {
        //     switch (tx_result) {
        //     case UartTxFifo::Result::FINISHED:
        //         hw.PrintLine("midi tx finished");
        //         break;
        //     case UartTxFifo::Result::WRITING:
        //         hw.PrintLine("midi tx writing");
        //         break;
        //     case UartTxFifo::Result::BUSY:
        //         hw.PrintLine("midi tx busy");
        //         break;
        //     default: break;
        //     }
        // }
        
        static Clock <uint32_t> clock;
        if ( clock(0, 30, System::GetNow() ) ) {
            static Change <bool> led_change[8];
            for (uint8_t led = 0; led < 8; ++led) {
                bool led_changed = led_change[led](leds[led]);
                if (led_changed) {
                    uint8_t sysEx[7] = {0xF0, 'L', 'E', 'D', led, leds[led], 0xF7};
                    midi_simple.sendSysEx(sysEx, sizeof(sysEx));
                }
            }

            // uint8_t byte_in[1];
            // if ( midi_simple.uart_handler.BlockingReceive(byte_in, 1, 0) == UartHandler::Result::OK )
            //     hw.PrintLine("Got: %d", byte_in[0]);
        }

        led_process();
        control_process();
    }
}