#include "daisy_dxc_mother.h"
#include "daisysp.h"
#include "NodeGraph.h"

#include "hid/MidiSimple.h"
#include "JasonDSP.h"

#define SAI_SR  SaiHandle::Config::SampleRate::SAI_48KHZ
#define SR      48000
#define FSR     48000.f
#define BS      48

using namespace daisy;
using namespace daisysp;

DaisyDxcMother hw;
MidiSimple midi_simple;

// #define MAX_DELAY static_cast<size_t>(48000 * 0.75f)
// #define VERB_SIZE static_cast<size_t>(48000 * 2.2f)

// static DSY_SDRAM_BSS DelayLine <float, MAX_DELAY> delay;
// static DSY_SDRAM_BSS ReverbUrsaMajor <VERB_SIZE, 15> reverb_ursa_major;

static ng::NodeGraph graph;

// ---- USB-CDC: ontvangst komt in een interrupt binnen, dus eerst in een ringbuffer ------------------------------
static constexpr size_t kRx = 4096;
static uint8_t rxBuf[kRx];
static volatile size_t rxW = 0, rxR = 0;

static void BootCheck(uint8_t b);

// USB-interrupt. BootCheck() staat hier en niet in de hoofdlus: een patch die de cpu helemaal opeet legt de hoofdlus stil, maar deze
// interrupt heeft een hogere prioriteit dan de audio (zie IrqPriorities()), dus `make flash` werkt dan nog steeds.
static void UsbRx(uint8_t* buf, uint32_t* len) {
  for (uint32_t i = 0; i < *len; i++) {
    BootCheck(buf[i]);
    size_t n = (rxW + 1) % kRx;
    if (n != rxR) { rxBuf[rxW] = buf[i]; rxW = n; }
  }
}

// ---- eigen USB-commando's (los van DaisyVizz) ---------------------------------------------------------------------
// 0x00 "DXC-..." 0x00: geen geldig COBS-frame (de eerste byte 'D' belooft 67 bytes zonder nul), dus de editor stuurt het nooit.
// De graph krijgt de bytes ook en weigert het frame.
//   "DXC-BOOTLOADER"  (bootloader.py, `make flash`): naar de bootloader, zonder tijdslimiet tot er geflasht is
//   "DXC-RESET"       (boottest.py): herstarten, net als de RESET-knop (via de bootloader)
static char cmdBuf[16];
static int cmdLen = -1;                          // tekens sinds de laatste 0x00; -1 = geen kandidaat (te lang)

static void BootCheck(uint8_t b) {
  if (b == 0) {
    if (cmdLen == 14 && !memcmp(cmdBuf, "DXC-BOOTLOADER", 14))
      System::ResetToBootloader(System::BootloaderMode::DAISY_INFINITE_TIMEOUT);
    if (cmdLen == 9 && !memcmp(cmdBuf, "DXC-RESET", 9)) NVIC_SystemReset();
    cmdLen = 0;
  } else if (cmdLen >= 0 && cmdLen < (int)sizeof cmdBuf) {
    cmdBuf[cmdLen++] = (char)b;
  } else {
    cmdLen = -1;
  }
}

static bool UsbWrite(const uint8_t* data, size_t len, void*) {
  // libDaisy: TransmitInternal geeft Result::OK als de bytes in de verzendbuffer staan; anders is USB bezig -> de kern probeert opnieuw.
  return hw.seed.usb_handle.TransmitInternal(const_cast<uint8_t*>(data), len) == UsbHandle::Result::OK;
}

// ---- opslaan in QSPI-flash (libDaisy: PersistentStorage) ----------------------------------------------------------
struct Saved {
  uint32_t len;
  uint8_t data[ng::kBlobMax];
  bool operator!=(const Saved& o) const { return len != o.len || memcmp(data, o.data, sizeof data) != 0; }
};
static PersistentStorage<Saved> storage(hw.seed.qspi);

// Profiler ('cpu per box' in de editor): TIM5 neemt ~20000 keer per seconde een steekproef van de instructie die nu draait.
// 19997 Hz: geen veelvoud van de bloksnelheid (1 kHz), anders valt elke steekproef steeds op dezelfde plek in het blok.
// Om process() te kunnen onderbreken staat TIM5 (prioriteit 0) boven de audio-DMA (1, zie IrqPriorities()). De timer loopt alleen
// zolang de profiler aan staat.
static TimerHandle profTim;
static void ProfTick(void*) { graph.profileSample(); }
static void ProfTimer(bool on) {
    if (on) profTim.Start(); else profTim.Stop();
}
static void ProfInit() {
    TimerHandle::Config tc;
    tc.periph     = TimerHandle::Config::Peripheral::TIM_5;
    tc.dir        = TimerHandle::Config::CounterDir::UP;
    tc.enable_irq = true;
    // de periode meteen bij Init: met auto-reload-preload gaat een latere SetPeriod pas in na de eerste overloop (2^32 tikken, ~18 s)
    tc.period     = System::GetPClk1Freq() * 2 / 19997 - 1;   // TIM5 tikt op 2x PCLK1 (zoals TimerHandle::GetFreq)
    profTim.Init(tc);                              // nog niet gestart
    HAL_NVIC_SetPriority(TIM5_IRQn, 0, 0);         // libDaisy zet 0x0f; boven de audio
    profTim.SetCallback(ProfTick);
    graph.setProfiler(ProfTimer);
}

// Interruptprioriteiten (0 = hoogst). libDaisy zet de audio-DMA en USB allebei op 0; bij gelijke prioriteit wint het laagste
// interruptnummer, dus de audio-DMA. Bij overbelasting (een blok kost meer dan 1 ms) kwam USB dan nooit meer aan de beurt.
// Nu: USB en TIM5 (profiler) 0, de audio-DMA 1. De audio hapert daar niet van: hij heeft een buffer en hoeft alleen binnen het blok
// klaar te zijn; de USB-interrupt kopieert maar een paar bytes (het echte werk, graph.feed(), gebeurt in de hoofdlus).
static const IRQn_Type kAudioDma[] = {DMA1_Stream0_IRQn, DMA1_Stream1_IRQn, DMA1_Stream3_IRQn, DMA1_Stream4_IRQn};  // SAI1 A/B, SAI2 A/B
static void IrqPriorities() {
    for (IRQn_Type irq : kAudioDma) HAL_NVIC_SetPriority(irq, 1, 0);
    HAL_NVIC_SetPriority(OTG_FS_IRQn, 0, 0);       // FS_INTERNAL (de USB-poort van de Seed); libDaisy zet hem al op 0
}

static bool SaveBlob(const uint8_t* blob, size_t len, void*) {
  Saved& s = storage.GetSettings();
  s.len = (uint32_t)len;
  memcpy(s.data, blob, len);
  storage.Save();
  return true;
}


// Overbelasting: een blok dat langer rekent dan het duurt (te laat). Wat er dan gebeurt kies je in de editor (keuzelijst
// 'overbelast: ...', DaisyVizz-commando OVERLOAD; graph.overloadMode(), bewaard met de patch):
//   0  gewoon doorgaan: de patch hapert rafelig; na 4 te late blokken op rij wordt er een overgeslagen (de uitgang blijft
//      zoals hij was, dus een oud stuk), zodat de hoofdlus af en toe tijd krijgt
//   1  na elk te laat blok het volgende overslaan en stilte geven: de patch hakkelt
//   2  idem, maar het vorige blok herhalen in plaats van stilte (gestotter/gezoem)
//   3  halve snelheid: de patch rekent de helft van de samples en elke sample klinkt twee keer (octaaf lager, half tempo) tot hij
//      weer op volle snelheid past; is ook dat te laat (> ~200%), dan zoals 0
// In alle modi blijft de hoofdlus dus draaien (soms traag): de editor blijft werken, en haal je een box weg dan herstelt alles,
// ook MIDI (wat tijdens de overbelasting binnenkwam kan deels verloren zijn). Elk te laat blok telt als overrun.
static constexpr int kLateRun = 4;               // modus 0/3: zoveel te late blokken op rij, dan een overslaan
static float holdOut[10][BS];                    // modus 2: het laatste blok
static float halfIn[10][BS], halfOut[10][BS];    // modus 3
static bool late = false, half = false;
static int lateRun = 0;                          // te late blokken op rij
static volatile bool mainTick = true;            // de hoofdlus heeft een ronde gedraaid (zet hij zelf aan het eind van elke ronde)
static bool skipping = false;                    // blokken overslaan tot de hoofdlus een ronde heeft gedraaid

void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size)
{
  // rekentijd van dit blok meten, zodat de editor het cpu-percentage kan tonen (graph.stats.max_load_us wordt na elk STATS-bericht gewist)
  // Met de ruwe timerstand: het verschil klopt ook als de 32-bit teller overloopt (elke ~18 s). Met System::GetUs() niet:
  // dat is de stand gedeeld door een getal, en over de overloop gaf dat af en toe 65535 us.
  static const uint32_t ticksPerUs = System::GetTickFreq() / 1000000;
  const uint8_t mode = size <= BS ? graph.overloadMode() : 0;
  const uint32_t blockUs = (uint32_t)(size * 1000000.f / FSR);
  // Overslaan: na een te laat blok (modus 1/2) of na kLateRun te late blokken op rij (modus 0/3). Daarna blijven overslaan tot de
  // hoofdlus een hele ronde heeft gedraaid; anders krijgt hij alleen het restje tot de volgende interrupt, en dat is vaak bijna niets.
  if (!skipping && ((late && (mode == 1 || mode == 2)) || lateRun >= kLateRun)) { skipping = true; mainTick = false; }
  if (skipping) {
    if (!mainTick) {
      if (mode == 1 || mode == 2)                // modus 0/3: de uitgang onaangeroerd laten (een oud stuk klinkt opnieuw)
        for (int c = 0; c < 10; c++)
          for (size_t i = 0; i < size; i++) out[c][i] = mode == 2 ? holdOut[c][i] : 0.f;
      return;
    }
    skipping = false; late = false; lateRun = 0;
  }
  if (mode != 3) half = false;
  const uint32_t t0 = System::GetTick();
  if (half) {
    const size_t h = (size + 1) / 2;
    const float* hi[10]; float* ho[10];
    for (int c = 0; c < 10; c++) {
      for (size_t i = 0; i < h; i++) halfIn[c][i] = in[c][2 * i];
      hi[c] = halfIn[c]; ho[c] = halfOut[c];
    }
    graph.process(hi, ho, h);
    for (int c = 0; c < 10; c++)
      for (size_t i = 0; i < size; i++) out[c][i] = halfOut[c][i / 2];
  } else {
    graph.process(in, out, size);
  }
  const uint32_t us = (System::GetTick() - t0) / ticksPerUs;
  if (us > graph.stats.max_load_us) graph.stats.max_load_us = us > 65535 ? 65535 : (uint16_t)us;
  late = us > blockUs;
  if (late) graph.stats.overruns++;
  lateRun = (late && (mode == 0 || mode == 3)) ? lateRun + 1 : 0;   // modus 1/2 slaan al na elk te laat blok over
  if (mode == 2)
    for (int c = 0; c < 10; c++) memcpy(holdOut[c], out[c], size * sizeof(float));
  if (mode == 3) {
    if (!half && late) half = true;                          // te zwaar: halve snelheid
    else if (half && 2 * us < blockUs * 95 / 100) half = false;   // op volle snelheid zou het weer passen
  }
}

void midi_handle(MidiSimple::RxResult rx_result) {
    static Change <MidiSimple::RxResult> rx_result_change(MidiSimple::RxResult::OK);
    // if (rx_result_change(rx_result)) {
    //     switch (rx_result) {
    //     case MidiSimple::RxResult::BUSY:
    //         hw.PrintLine("rx bezig");
    //         break;
    //     case MidiSimple::RxResult::OK:
    //         hw.PrintLine("rx klaar");
    //         break;
    //     case MidiSimple::RxResult::NO_DATA:
    //         hw.PrintLine("rx geen data");
    //         break;
    //     case MidiSimple::RxResult::SYS_EX_TOO_LONG:
    //         hw.PrintLine("rx sys ex te lang");
    //         break;
    //     case MidiSimple::RxResult::BUFFER_END:
    //         hw.PrintLine("rx einde van buffer");
    //         break;
    //     default: break;
    //     }
    // }

    if ( rx_result == MidiSimple::RxResult::OK) {
        MidiSimple::Received mess = midi_simple.received;
        // hw.PrintLine("type: %d, chan: %d, data_1: %d, data_2: %d", mess.type, mess.channel, mess.data_1, mess.data_2);

        // mess.type is al de hele statusnibble (0x80..0xE0), en data[0] is de statusbyte zelf: d1/d2 staan in data[1]/data[2].
        // (Was: 0x80 + (type << 4) + ch -> na afkappen tot 8 bit altijd 0x80|ch = Note Off, en d1/d2 een byte verschoven.)
        if ((uint8_t)mess.type < 0xF0)
            graph.midiIn((uint8_t)mess.type | mess.channel, mess.data_1, mess.data_2);

        // switch (mess.type) {
        // case MidiSimple::Type::NoteOff:
        // case MidiSimple::Type::NoteOn: {
        //     buttons[mess.data_1] = mess.data_2 > 0;
        //     // hw.PrintLine("b %d, v %d", mess.data_1, buttons[mess.data_1]);
        //     // uint8_t sysEx[7] = {0xF0, 'L', 'E', 'D', mess.data_1, mess.data_2 > 0, 0xF7};
        //     // midi_simple.sendSysEx(sysEx, sizeof(sysEx));
        // }   break;
        // case MidiSimple::Type::ControlChange: {
        //     static uint16_t nums[128];
        //     static uint16_t lastnum = 0;
        //     static uint16_t nrpn = 0;
        //     static bool     nrpn_busy = false;

        //     const uint16_t num = mess.data_1;
        //     nums[num] = mess.data_2;

        //     if (                        num == 98 && lastnum == 99 ) {
        //         nrpn = (nums[99] << 7) | (nums[98]);
        //         nrpn_busy = true;
        //     } else if ( nrpn_busy &&    num == 6 && lastnum == 98) {
        //         // nrpn_busy wordt hier niet op false gezet.
        //     } else {
        //         if (    nrpn_busy &&    num == 38 && lastnum == 6 ) {
        //             const uint16_t nrpn_data = (nums[6] << 7) | (nums[38]);
        //             if (nrpn < sizeof(controls))
        //                 controls[nrpn] = nrpn_data / 16383.f;
        //         }
                
        //         nrpn_busy = false;
        //     }

        //     lastnum = num;
        // }   break;
        // case MidiSimple::Type::SysExStart:
        //     if (
        //         mess.data[1] == 'c'
        //     &&  mess.data[2] == 't'
        //     &&  mess.data[3] == 'r'
        //     ) {
        //         uint8_t num = mess.data[4];
        //         uint16_t msb = mess.data[5];
        //         uint16_t lsb = mess.data[6];

        //         hw.seed.PrintLine("num: %d, msb: %d, lsb: %d", num, msb, lsb);

        //         if (num < 32)
        //             controls[num]       = (float)((msb << 7) | (lsb)) / 16383.f;
        //     }
        //     break;
        // default:
        //     break;
        // }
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
        auto* ring_rx = static_cast<MidiSimple::RingBuffer_t*> (void_ring_rx);
        ring_rx->Overwrite(data, length);

        // hw.PrintLine("c ok");
    } else {
        // hw.PrintLine("c er");
    }
}

int main(void)
{
	hw.Init(true); // 480 MHz (boost)
    // bool wait_until_serial_monitor_connect = false;
    // hw.seed.StartLog(wait_until_serial_monitor_connect);

    // midi init
    MidiSimple::Config midi_config;
    midi_config.periph = MidiSimple::Config::Peripheral::UART_5;
    midi_config.tx = seed::D6;
    midi_config.rx = seed::D5;
    MidiSimple::InitResult midi_init_result = midi_simple.Init(midi_config, rx_idle_callback);

    static Saved defaults = {};          // static: ca. 18 kB, past niet op de stack
    storage.Init(defaults);
    Saved& s = storage.GetSettings();
    graph.init(FSR);
    graph.setWriter(UsbWrite);
    graph.setSaver(SaveBlob);
    graph.setOverloadModes(true);        // de editor kiest wat AudioCallback bij overbelasting doet
    ProfInit();                          // profiler ('cpu per box'): TIM5, start pas als de editor hem aanzet
    if (s.len > 0 && s.len <= sizeof s.data) graph.deserialize(s.data, s.len);

	hw.SetAudioBlockSize(BS); // number of samples handled per callback
	hw.SetAudioSampleRate(SAI_SR);
    // USB boven de audio zetten VOOR de audio start: anders stoort de audio-interrupt (gelijke prioriteit, en bij gelijktijdigheid wint
    // hij) het aanmelden bij de PC. Dan ontbrak soms het serienummer en weigerde Windows de poort (foutcode 10), ~1 op 3 keer opstarten.
    IrqPriorities();
	hw.StartAudio(AudioCallback);         // eerst de audio: die hoeft niet op USB te wachten

    hw.seed.usb_handle.Init(UsbHandle::FS_INTERNAL);
    System::Delay(500);
    hw.seed.usb_handle.SetReceiveCallback(UsbRx, UsbHandle::FS_INTERNAL);
    IrqPriorities();                     // nog eens: de USB-init zet OTG_FS zelf (ook op 0, maar zo blijft het kloppen)
    
    switch (midi_init_result) {
        case MidiSimple::InitResult::OK: {
            hw.seed.PrintLine("midi initialized");
            uint8_t DXCinit[] = {0xF0, 'D', 'X', 'C', 'i', 'n', 'i', 't', 0xF7};
            midi_simple.sendSysEx(DXCinit, sizeof(DXCinit));
        }    break;
        case MidiSimple::InitResult::ERROR:
            hw.seed.PrintLine("midi init ERROR");
            break;
        default:
            break;
    }

	while(1) {
        // System::Delay(100);
        // MIDI in: de ruwe UART-bytes rechtstreeks naar de graph. Zijn parser doet running status, realtime-bytes midden
        // in een bericht en sysex goed (MidiSimple::read() niet), en NRPN-zenders sturen hun CC 99/98/6/38 vrijwel altijd met running status.
        {
            uint8_t raw[64];
            size_t n = 0;
            while (n < sizeof raw && midi_simple.ring_receive.readable())
                raw[n++] = midi_simple.ring_receive.ImmediateRead();
            if (n) graph.midiIn(raw, n);
        }
        // Alleen de TX van MidiSimple::process(), niet process() zelf: die leest via read() ook de ontvangstring. Kwamen er tussen
        // het leeghalen hierboven en process() bytes binnen (UART-interrupt), dan at read() ze op en kreeg de graph ze nooit
        // (bijv. een noot-uit: de noot bleef ingedrukt, en midi.pitch sprong bij het loslaten van een andere noot terug naar die noot).
        if (midi_simple.ring_transmit.readable()) {
            uint8_t tx = midi_simple.ring_transmit.ImmediateRead();
            midi_simple.uart_handler.BlockingTransmit(&tx, 1, 1);
        }
        MidiSimple::RxResult rx_result = MidiSimple::RxResult::OK;
        // toch wel rx ook gaan ringbufferen:
        //  als volgt:
        //      - in while loop schrijf zolang er data binnenkomt naar de ringbuffer.
        //      - geen data na 1 ms? verwerk dan de midi ()
        //      - return uit while loop als: geen rx byte && ringbuffer empty

        // MidiSimple::RxResult rx_result = midi_simple.read();

        // 1. bytes van de PC (editor) naar de graph
        while (rxR != rxW) { graph.feed(rxBuf[rxR]); rxR = (rxR + 1) % kRx; }   // BootCheck zit in UsbRx (interrupt)

        // 2. MIDI-ontvangst gaat al via de ruwe bytes hierboven; midi_handle() (via MidiSimple::read) zou elk bericht dubbel
        //    of met de running-status-fout doorgeven, dus niet allebei gebruiken.
        (void)rx_result;
        

        //    en wat de graph aan MIDI maakt (midi.ccout / midi.noteout) naar de UART
        uint8_t msg[3];
        while (graph.midiOut(msg)) {
            size_t n = ((msg[0] & 0xF0) == 0xC0 || (msg[0] & 0xF0) == 0xD0) ? 2 : 3;
            midi_simple.send(msg, n);
        }
        //    en sysex (midi.sysexout / midi.sysexoutbuf): alleen een bericht ophalen als het zeker in de TX-ring past, anders
        //    blijft het in de graph wachten (en wacht de box tot er weer ruimte is) in plaats van verloren te gaan
        static uint8_t sysex[ng::NodeGraph::kSysexMax];
        size_t sn;
        while (midi_simple.ring_transmit.writable() >= sizeof(sysex) && (sn = graph.sysexOut(sysex, sizeof(sysex))) > 0)
            midi_simple.sendSysEx(sysex, sn);

        // 3. waarden, dump, opslaan, statistieken naar de editor
        graph.poll(System::GetNow());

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
            // static Change <bool> led_change[8];
            // for (uint8_t led = 0; led < 8; ++led) {
            //     bool led_changed = led_change[led](leds[led]);
            //     if (led_changed) {
            //         uint8_t sysEx[7] = {0xF0, 'L', 'E', 'D', led, leds[led], 0xF7};
            //         midi_simple.sendSysEx(sysEx, sizeof(sysEx));
            //     }
            // }

            // uint8_t byte_in[1];
            // if ( midi_simple.uart_handler.BlockingReceive(byte_in, 1, 0) == UartHandler::Result::OK )
            //     hw.PrintLine("Got: %d", byte_in[0]);
        }

        led_process();
        mainTick = true;                     // overbelasting: de audio slaat blokken over tot hier (zie AudioCallback)
    }
}