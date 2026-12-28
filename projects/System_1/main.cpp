#include "daisy_seed.h"
#include "daisysp.h"

#include "I2cMchMother.h"
#include "ADAU1979_I2C_REGISTER.h"
#include "AK4438_I2C_REGISTER.h"

#include "Midi.h"
#include "JasonDSP.h"
#include "States.h"

#define SAI_SR  SaiHandle::Config::SampleRate::SAI_48KHZ
#define SR      48000
#define FSR     48000.f

// 1: also build the parts that are not finished yet. They need POT, preset, gate_recorder and the FILT_..._IN inputs,
// which are not defined anywhere.
#define SYSTEM_1_UNFINISHED 0

#define TRIANGLE_IN         in[2][sample]
#define SQUARE_IN           in[3][sample]
#define NOISE_IN            in[4][sample]

#define FILTER_MIX_OUT      out[0][sample]
#define VOICE_MIX_OUT       out[1][sample]

#define CLOCK_OUT           out[2][sample]
#define TRIG_OUT            out[3][sample]
#define ACCENT_OUT          out[4][sample]

#define PITCH_OUT           out[5][sample]
#define PITCH_DECAY_OUT     out[6][sample]
#define VCA_DECAY_OUT       out[7][sample]


using namespace daisy;
using namespace daisysp;

DaisySeed hw;
Midi midi_simple;

I2cMchMother i2c_mch_mother;
typedef ADAU1979_I2C_REGISTER::DeviceAddress AdcAddr;
typedef ADAU1979_I2C_REGISTER::RegisterAddress AdcReg;
typedef AK4438_I2C_REGISTER::DeviceAddress DacAddr;
typedef AK4438_I2C_REGISTER::RegisterAddress DacReg;

I2cMchMother::DeviceRegister adc_register_data[] = {
//  {device adress,   register adress,    register data},

    {AdcAddr::CHAN_1_TO_4,    AdcReg::M_POWER,            0b00000001},
    {AdcAddr::CHAN_1_TO_4,    AdcReg::PLL_CONTROL,        0b01000011},
    // {CHAN_1_TO_4, BLOCK_POWER_SAI,    0b00111111},
    {AdcAddr::CHAN_1_TO_4,    AdcReg::SAI_CTRL0,          0b00011010},
    {AdcAddr::CHAN_1_TO_4,    AdcReg::SAI_CTRL1,          0b00001000},
    {AdcAddr::CHAN_1_TO_4,    AdcReg::SAI_CMAP12,         0b00010000},
    {AdcAddr::CHAN_1_TO_4,    AdcReg::SAI_CMAP34,         0b00110010},
    {AdcAddr::CHAN_1_TO_4,    AdcReg::DC_HPF_CAL,         0b00000000},

    {AdcAddr::CHAN_5_TO_8,    AdcReg::M_POWER,            0b00000001},
    {AdcAddr::CHAN_5_TO_8,    AdcReg::PLL_CONTROL,        0b01000011},
    // {CHAN_5_TO_8, BLOCK_POWER_SAI,    0b00111111},
    {AdcAddr::CHAN_5_TO_8,    AdcReg::SAI_CTRL0,          0b00011010},
    {AdcAddr::CHAN_5_TO_8,    AdcReg::SAI_CTRL1,          0b00001000},
    {AdcAddr::CHAN_5_TO_8,    AdcReg::SAI_CMAP12,         0b01010100},
    {AdcAddr::CHAN_5_TO_8,    AdcReg::SAI_CMAP34,         0b01110110},
    {AdcAddr::CHAN_5_TO_8,    AdcReg::DC_HPF_CAL,         0b00000000},
};

size_t adc_register_amount = sizeof(adc_register_data) / sizeof(adc_register_data[0]);

I2cMchMother::DeviceRegister dac_register_data[] = {
//  {device adress,     register adress,    register data},

    {DacAddr::CHAN_1_TO_8,      DacReg::CONTROL_1,          0b10001100},
    {DacAddr::CHAN_1_TO_8,      DacReg::CONTROL_2,          0b00100010},
    {DacAddr::CHAN_1_TO_8,      DacReg::CONTROL_3,          0b00000000},
    {DacAddr::CHAN_1_TO_8,      DacReg::L1CH_ATT,           0b11111111},
    {DacAddr::CHAN_1_TO_8,      DacReg::R1CH_ATT,           0b11111111},
    {DacAddr::CHAN_1_TO_8,      DacReg::CONTROL_4,          0b00000000},
    {DacAddr::CHAN_1_TO_8,      DacReg::CONTROL_6,          0b00000001},
    {DacAddr::CHAN_1_TO_8,      DacReg::CONTROL_7,          0b00000000},
    {DacAddr::CHAN_1_TO_8,      DacReg::CONTROL_8,          0b10001101},
    {DacAddr::CHAN_1_TO_8,      DacReg::CONTROL_9,          0b00001100},
    {DacAddr::CHAN_1_TO_8,      DacReg::CONTROL_10,         0b00000000},
    {DacAddr::CHAN_1_TO_8,      DacReg::CONTROL_11,         0b00000000},
    {DacAddr::CHAN_1_TO_8,      DacReg::CONTROL_12,         0b01010000},
    {DacAddr::CHAN_1_TO_8,      DacReg::L2CH_ATT,           0b11111111},
    {DacAddr::CHAN_1_TO_8,      DacReg::R2CH_ATT,           0b11111111},
    {DacAddr::CHAN_1_TO_8,      DacReg::L3CH_ATT,           0b11111111},
    {DacAddr::CHAN_1_TO_8,      DacReg::R3CH_ATT,           0b11111111},
    {DacAddr::CHAN_1_TO_8,      DacReg::L4CH_ATT,           0b11111111},
    {DacAddr::CHAN_1_TO_8,      DacReg::R4CH_ATT,           0b11111111},
};

size_t dac_register_amount = sizeof(dac_register_data) / sizeof(dac_register_data[0]);

States <float, 32> controls;
States <bool, 8> buttons;
bool leds[8];

PulseDelay <uint32_t> gate;

void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size)
{
    const size_t chan_amt = hw.audio_handle.GetChannels();
    // float mixOut = 0.f;

	for (size_t sample = 0; sample < size; sample++)
	{
        for (size_t chan = 0; chan<chan_amt; ++chan) {
            // mixOut += in[chan][sample];
            out[chan][sample] = in[chan][sample];
        }

        // out[0][sample] = in[2][sample];
        // out[2][sample] = in[0][sample];
        out[0][sample] = in[0][sample] + in[2][sample];

        const int seq_length = 8;
        static Delta <int8_t> button_delta[seq_length];
        static bool gates[seq_length] = {1, 1, 1, 1, 1, 1, 1, 1};

        for ( int i = 0; i < seq_length; ++i) {
            auto delta = button_delta[i](buttons.get(i));
            gates[i] = delta > 0 ? ! gates[i] : gates[i];
        }

        // static float sequence[seq_length] = {0, 0, 2, 12, 5, 24, 6, 3};
        static Step step(seq_length);

        const uint32_t t_thresh = 500;
        uint32_t t_now = System::GetNow();
        static uint32_t t_0 = t_now;
        uint32_t t_diff = t_now - t_0;
        bool clock_out = t_diff >= t_thresh;
        t_0 = clock_out ? t_now : t_0;

        static Delta <int> clock;
        clock_out = clock(in[9][sample] > 0.2) > 0;

        static int count = 0;
        count = clock_out ? step() : count;

        uint8_t map[seq_length] = {0, 2, 4, 6, 7, 5, 3, 1};
        int step_out = map[count];
        
        out[7][sample] = in[9][sample];
        out[8][sample] = gate(in[9][sample] > 0.2, 5, t_now) * gates[step_out];

        static Lowpass ctr_slew[seq_length];
        for ( int i = 0; i < seq_length; ++i) {
            ctr_slew[i](controls.get(i), 1 / mstosamps(10.f, FSR));
        }

        static float last_pitch = 0;
        float pitch = gates[step_out] ? ctr_slew[step_out].out : last_pitch;
        out[9][sample] = pitch * 0.8f;
        last_pitch = pitch;

        for (int led = 0; led < seq_length; ++led ) {
            leds[led] = gates[led];
        }
        leds[step_out] = ! leds[step_out];

#if SYSTEM_1_UNFINISHED
        // Filterbank morph
        float filter_morph = controls.get(preset + POT::FILTER_MORPH);
        const int filter_bank_size = 4;
        float filter_bank_inputs[filter_bank_size] = {FILT_HIGH_IN, FILT_MIDHIGH_IN, FILT_MIDLOW_IN, FILT_LOW_IN};
        float filter_mix = morph(filter_morph, filter_bank_inputs, filter_bank_size);
        FILTER_MIX_OUT = filter_mix;

        // VCO morph + noise
        float vco_morph = controls.get(preset + POT::WAVE_MORPH);
        const int vco_type_amt = 2;
        float vco_inputs[vco_type_amt] = {TRIANGLE_IN, SQUARE_IN};
        float vco_mix = morph(vco_morph, vco_inputs, vco_type_amt);
        VOICE_MIX_OUT = vco_mix + NOISE_IN * controls.get(preset + POT::NOISE);
#endif
	}

    controls.process();
    buttons.process();
}

void midi_handle(Midi::RxResult rx_result) {
    static Change <Midi::RxResult> rx_result_change(Midi::RxResult::OK);

    if ( rx_result == Midi::RxResult::OK) {
        Midi::Received mess = midi_simple.received;
        // hw.PrintLine("type: %d, chan: %d, data_1: %d, data_2: %d", mess.type, mess.channel, mess.data_1, mess.data_2);

        switch (mess.type) {
        case Midi::Type::NoteOff:
        case Midi::Type::NoteOn: {
            if ( mess.data_1 < buttons.amount)
                buttons.set(mess.data_1, mess.data_2 > 0);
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
                    if (nrpn < controls.amount)
                        controls.set(nrpn, nrpn_data / 16383.f);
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

                hw.PrintLine("num: %d, msb: %d, lsb: %d", num, msb, lsb);

                if (num < controls.amount)
                    controls.set(num, (float)((msb << 7) | (lsb)) / 16383.f);
            }
            break;
        default:
            break;
        }
    }
}

#if SYSTEM_1_UNFINISHED
void control_process() {
    enum SW {
        PRESET_1    = 0,
        PRESET_2    = 0,
        PRESET_3    = 0,
        PRESET_4    = 0,
        RESET       = 4,
        TAP_TEMPO   = 6,
        REC_TRIG    = 7
    };



    if (buttons.get_rising(SW::PRESET_1))          gate_recorder.reset();
    if (buttons.get_rising(SW::PRESET_2))          gate_recorder.reset();
    if (buttons.get_rising(SW::PRESET_3))          gate_recorder.reset();
    if (buttons.get_rising(SW::PRESET_4))          gate_recorder.reset();

    if (buttons.get_rising(SW::RESET))          gate_recorder.reset();
    if (buttons.get_rising(SW::TAP_TEMPO))      ;//tap clock tempo
    if (buttons.get_rising(SW::REC_TRIG))       gate_recorder.recstate = ! gate_recorder.recstate;

    controls.process();
    buttons.process();
}

#endif

void mcu_led();

void visual_process() {
    mcu_led();

    static Change <bool> led_change[8];
    for (uint8_t led = 0; led < 8; ++led) {
        bool led_changed = led_change[led](leds[led]);
        if (led_changed) {
            uint8_t sysEx[7] = {0xF0, 'L', 'E', 'D', led, leds[led], 0xF7};
            midi_simple.sendSysEx(sysEx, sizeof(sysEx));
        }
    }
}

void mcu_led() {
    static auto t_0 = System::GetNow();
    auto t_now = System::GetNow();
    uint32_t t_diff = t_now - t_0;

    static bool toggle = 1;
    if ( t_diff > 500 ) {
        t_0 = t_now;
        hw.SetLed(toggle);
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

void main_loop() {
    while(1) {
        midi_handle(midi_simple.process());

        // static Clock <uint32_t> clock_control_process;
        // if ( clock_control_process(0, 1, System::GetNow() ) ) {
        //     control_process();
        // }
        
        static Clock <uint32_t> clock_visual_proccess;
        if ( clock_visual_proccess(0, 30, System::GetNow() ) ) {
            visual_process();
        }
    }
}

int main(void)
{
    controls.init();
    buttons.init();
    memset(leds, 0, sizeof(leds));

	hw.Init(); //this inits seed
    bool wait_until_serial_monitor_connect = false;
    hw.StartLog(wait_until_serial_monitor_connect);

    // midi init
    Midi::Config midi_config;
    midi_config.periph = Midi::Config::Peripheral::UART_5;
    midi_config.tx = seed::D6;
    midi_config.rx = seed::D5;
    Midi::InitResult midi_init_result = midi_simple.Init(midi_config, rx_idle_callback);

    i2c_mch_mother.Init();
    // Init dac through I2C.
    i2c_mch_mother.Transmit(dac_register_data, dac_register_amount);
    System::Delay(10);

	/**
     * Config External Codec.
     * All of these variable members must be initialized, otherwise they are undefined.
     *  */
    SaiHandle::Config sai_2_config;
    sai_2_config.periph          = SaiHandle::Config::Peripheral::SAI_2;
    sai_2_config.sr              = SAI_SR;
    sai_2_config.bit_depth       = SaiHandle::Config::BitDepth::SAI_32BIT;
    sai_2_config.channel_amount  = SaiHandle::Config::ChannelAmount::CH_AMT_8;

    sai_2_config.a_dir           = SaiHandle::Config::Direction::RECEIVE;
    sai_2_config.b_dir           = SaiHandle::Config::Direction::TRANSMIT;

    sai_2_config.a_protocol      = SaiHandle::Config::Protocol::TDM_ACTIVE_HIGH_I2S;
    sai_2_config.b_protocol      = SaiHandle::Config::Protocol::TDM_ACTIVE_HIGH_MSB;

    sai_2_config.pin_config.fs   = seed::D27;
    sai_2_config.pin_config.mclk = seed::D24;
    sai_2_config.pin_config.sck  = seed::D28;
    sai_2_config.pin_config.sa   = seed::D26;
    sai_2_config.pin_config.sb   = seed::D25;

	hw.InitExternal(sai_2_config); // this inits the external audio interface

	hw.SetAudioBlockSize(48); // number of samples handled per callback
	hw.SetAudioSampleRate(sai_2_config.sr);
	hw.StartAudio(AudioCallback);

    // Wacht op PLL stabilisatie van de ADAU1979 ADC. Max 10 ms. 20 ms voor de zekerheid.
    System::Delay(20);

    // Init adc through I2C.
    i2c_mch_mother.Transmit(adc_register_data, adc_register_amount);
    // Reset dac, prevents digital startup noise
    I2cMchMother::DeviceRegister ak4438_reset = {DacAddr::CHAN_1_TO_8, DacReg::CONTROL_1, 0b10001101};
    i2c_mch_mother.Transmit(&ak4438_reset, 1);
    
    switch (midi_init_result) {
        case Midi::InitResult::OK: {
            hw.PrintLine("midi initialized");
            uint8_t DXCinit[] = {0xF0, 'D', 'X', 'C', 'i', 'n', 'i', 't', 0xF7};
            midi_simple.sendSysEx(DXCinit, sizeof(DXCinit));
        }    break;
        case Midi::InitResult::ERROR:
            hw.PrintLine("midi init ERROR");
            break;
        default:
            break;
    }

	main_loop();
}