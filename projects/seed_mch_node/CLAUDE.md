# CLAUDE.md

Firmware for a Daisy Seed (STM32H750) on the **DXC Mother** multichannel board. It runs a live-patchable
node graph (`ng::NodeGraph`, from DaisyVizz in `../../DaisyVizz`) that a PC editor edits over USB-CDC, with UART MIDI in and out
and the patch saved to QSPI flash.

## Build / flash

From this directory (Git Bash or the VS Code tasks in `.vscode/tasks.json`):

```sh
make clean; make              # -> build/main.elf / main.bin
make program-boot             # once per Seed: flash the Daisy bootloader (DFU mode: hold BOOT, press RESET; VS Code task `program-boot`)
make flash                    # flash the app over USB: bootloader.py puts the running app into the bootloader, dfu-util -w waits and flashes (VS Code task `flash`); if that fails, press RESET
make program-dfu              # flash the app over USB (press RESET, then flash while the bootloader LED pulses)
DEBUG=1 make                  # debug build
```

- The app runs from SRAM via the **Daisy bootloader** (`APP_TYPE = BOOT_SRAM` in the Makefile). With the DaisySP nodes
  the code is ≈ 161 KB, more than the 128 KB internal flash. The bootloader keeps the app in QSPI from `0x90040000` and
  copies it to SRAM at boot. `make program-boot` installs the **2000 ms** bootloader (`BOOT_BIN` in the Makefile): it waits ≈ 2 s for DFU first, so RESET always gets you in, even when the app is stuck (e.g. an overloaded patch starves the main loop, where `BootCheck()` runs). The 10 ms variant boots faster but leaves `make flash` as the only way in. `make program` (ST-Link to internal flash) and the VS Code tasks
  `program` / `build_and_program` no longer work: libDaisy refuses them for a bootloader app.
- Linker script: `../../DaisyVizz/core/STM32H750IB_sram_bss.lds` (`LDSCRIPT` in the Makefile). It is stock libDaisy's
  `STM32H750IB_sram.lds` with `.bss` in SRAM instead of DTCM, because the static data (≈ 229 KB) does not fit in the 128 KB DTCM.
- DaisySP nodes: `USE_DAISYSP = 1` in the Makefile (`NodeGraphDaisySP.cpp`, `-DNG_DAISYSP`). `make USE_DAISYSP=0` builds without them
  (the editor then refuses those nodes), but the app type stays `BOOT_SRAM`.
- libDaisy and DaisySP must be built first (`make` in `../../libDaisy` and `../../DaisySP`, or the task `build_all`).
- Typical size: SRAM ≈ 93% of 480 KB (code + `.bss`), DTCM ≈ 1%, SDRAM ≈ 60 MB (NodeGraph's big pool).
- Known warnings: `daisy_dxc_mother.h` uses `inline` variables (C++17) while the build uses `-std=gnu++14`. They're harmless.
- Debugging: `.vscode/launch.json` (Cortex-Debug, ST-Link/openocd) loads `build/main.elf`. Its pre-launch task is
  `build_all_debug`. Not yet tried with the `BOOT_SRAM` build (the ELF now loads into SRAM, not internal flash).
- There are no unit tests here. NodeGraph's own tests are in `../../DaisyVizz/test/`.

## Dependencies (outside this folder)

All four libraries are git submodules at the root of the **DaisyMultichannel** repo (`github.com/JaysonDirkz/DaisyMultichannel`).
After cloning: `git submodule update --init` (not `--recursive`: libDaisy's own submodules are not needed).


| What | Where | Notes |
|---|---|---|
| libDaisy (**modified**) | `../../libDaisy` (git submodule) | Must be on branch `TDM_multichannel_audio` (the commit this repo records; check with `git submodule status`): SAI2 TDM support in `src/per/sai.*`, both SAIs combined in one audio callback (`src/hid/audio.cpp`), and the board headers. Plain upstream libDaisy **won't compile** this project. After switching, run `git submodule update libDaisy` and rebuild libDaisy. The branch is on your fork, `JaysonDirkz/libDaisy` (which `.gitmodules` points to); add Electro-Smith's repo as `upstream` to pull their updates |
| Board support `DaisyDxcMother` | `../../libDaisy/src/daisy_dxc_mother.h` | Seed init, I2C codec register tables, SAI2 8-ch TDM config |
| `MidiSimple` (UART MIDI) | `../../libDaisy/src/hid/MidiSimple.h` + `.cpp` | Your own driver (not Electro-Smith's `hid/midi.h`): DMA circular RX into a ring buffer, TX ring buffer sent one byte per `process()`, send helpers with validation. Registered in libDaisy's `Makefile`/`CMakeLists.txt`, so rebuild libDaisy after changes |
| `UartTxFifo` | `../../libDaisy/src/per/UartTxFifo.h` | Older header-only TX FIFO; not used by this project |
| DaisySP | `../../DaisySP` (submodule, Electro-Smith's repo) | Must be on **master**, not the tag `v1.0.0`: DaisyVizz's `NodeGraphDaisySP.cpp` needs `LadderFilter` and `PitchShifter::Process(const float&)`. Rebuild after updating |
| JasonDSP | `../../JasonDSP/JasonDSP.h` (submodule, `JaysonDirkz/JasonDSP`) | Header-only helpers (`Change`, `Clock`, `Slide`, `Lowpass`, `RMS`, `wrap`, `dbtoa`, ...). Included via `JASONDSP_DIR` in the Makefile. Sibling projects (`../MchMother`, ...) still have their own older copies |
| NodeGraph engine | `../../DaisyVizz/core/` (submodule, `JaysonDirkz/DaisyVizz`) | `NodeGraph.cpp` and `NodeGraphDaisySP.cpp` compiled via the Makefile; `ng_types.h` is **generated**; also holds the linker script |
| Node definitions | `../../DaisyVizz/shared/nodes.json` | Single source of truth; regenerate with `python3 tools/gen_header.py` (in `DaisyVizz/`) |
| PC editor | `../../DaisyVizz/editor/editor.py` | Dear PyGui; `pip install dearpygui pyserial` |
| Node reference | `../../DaisyVizz/NODES.md`, `../../DaisyVizz/core/README.md` | Full node list and integration API |

DaisyVizz is its own repo: change it there (in `../../DaisyVizz`, commit and push), then commit the new submodule commit here.
Changes to `NodeGraph.*` affect this firmware directly.

## Hardware / audio layout

- `DaisyDxcMother::Init()` sets up SAI2 at 48 kHz, 32 bit, **8-ch TDM** (A = RX from 2× ADAU1979 ADC, B = TX to the AK4438 DAC;
  pins D24–D28). The codecs are configured over I2C (D11/D12). `StartAudio()` calls `codec.Init_2()` **after** audio starts,
  because the ADAU1979 PLL needs the clocks to lock.
- Audio callback channels: `in/out[0..1]` = onboard Seed codec (SAI1), `in/out[2..9]` = DXC Mother codecs (SAI2).
  That gives 10 in and 10 out, which matches NodeGraph's `io.adc`/`io.dac` = 10 in `nodes.json`. If you change the channel count,
  change both.
- Block size 48, sample rate 48 kHz (`BS`, `SR`/`FSR` in `main.cpp`). The CPU runs at 480 MHz: `hw.Init(true)` (`DaisyDxcMother::Init(bool boost)`
  in the libDaisy fork; the other projects keep the default 400 MHz).
- MIDI: UART5, TX = D6, RX = D5. On a successful init it sends SysEx `F0 'DXCinit' F7`.
- The LED blinks at 1 Hz as a heartbeat (`led_process`).

## Runtime architecture (`main.cpp`)

**Audio interrupt:** `AudioCallback` calls `graph.process(in, out, size)` and times it with `System::GetTick()` differences into
`graph.stats.max_load_us` (the editor shows this as cpu%). A block that computes longer than it lasts counts as an overrun
(`graph.stats.overruns`, cleared after each STATS). What happens then is picked on the fly in the editor (list
"overload: ..." in the Device menu, DaisyVizz command OVERLOAD, protocol 17; `graph.setOverloadModes(true)` enables it, `graph.overloadMode()` reads it,
and it is saved with the patch): 0 = keep processing (ragged; default), 1 = skip the next block with silence, 2 = skip it and repeat the previous block,
3 = half speed (process half the samples, each played twice: octave down, half tempo) until it fits again. Modes 0 and 3 skip a block
after 4 late ones in a row. Every skip lasts until the main loop has done one full round (`mainTick`), so in all modes the editor keeps
working (slowly) and removing a box recovers everything, MIDI included. Tested on the Daisy up to 40 ladders (~300%).
Nothing else may run in the callback.

**Interrupt priorities:** `IrqPriorities()` puts the audio DMA (DMA1 streams 0/1/3/4) at 1 and USB (OTG_FS) at 0, so `UsbRx` (and
`BootCheck` in it) still runs when the audio interrupt eats all the time. It must run **before** `StartAudio`: audio starts before USB,
and with equal priority the audio interrupt disturbed USB enumeration. About 1 in 3 boots then failed (Windows code 10, often a port
without serial number, e.g. COM10). Measured with `boottest.py`: 20/20 resets and 5/5 flashes OK after the fix.

**Profiler:** `ProfInit()` sets up TIM5 at 19997 Hz (not a multiple of the 1 kHz block rate) and `graph.setProfiler(ProfTimer)`.
When the editor's "CPU per Box" checkbox (View menu) is on, `ProfTimer(true)` lowers the audio DMA IRQs (DMA1 streams 0/1/3/4) to priority 1,
gives TIM5 priority 0 and starts it; each tick calls `graph.profileSample()`. Off restores everything (audio DMA back to 0).
The period must be given to `TimerHandle::Init`: with auto-reload preload, a later `SetPeriod` only applies after the first overflow (~18 s).
Measured with patch.json: about +2% cpu while on, 0 while off (DaisyVizz protocol 16).

**Main loop**, in order:
1. Raw MIDI bytes: drain `midi_simple.ring_receive` (filled by the UART DMA idle callback `rx_idle_callback`)
   and send them to `graph.midiIn(raw, n)`. NodeGraph's parser handles running status, realtime bytes and sysex.
2. `midi_simple.process()`: since the RX ring is already empty, this effectively only sends one TX byte per loop.
3. USB-CDC bytes from the editor: `UsbRx` (interrupt) writes to the `rxBuf` ring (4 KB), and the loop sends each byte to `graph.feed()`.
4. `graph.midiOut()` sends messages to `midi_simple.send()` (2 bytes for 0xC0/0xD0, otherwise 3).
   Then `graph.sysexOut()` sends sysex to `midi_simple.sendSysEx()`, but only while the TX ring has room for `kSysexMax` bytes (otherwise the message waits in the graph).
5. `graph.poll(now)` sends values, dumps, saves and stats to the editor.

**Persistence:** `PersistentStorage<Saved>` on QSPI. `graph.setSaver(SaveBlob)` stores the serialized blob (`ng::kBlobMax`).
At boot, `graph.deserialize()` restores it before audio starts. `static Saved defaults` is static on purpose (≈28.7 kB, too big for the stack).
The storage sits at QSPI offset 0. The bootloader leaves the first 256 KB of QSPI untouched (the app starts at `0x90040000`), so they don't clash.
When the blob format changes (as with DaisyVizz protocol 12), the Daisy rejects the old patch once at boot and starts empty.

**Memory:** NodeGraph has one memory pool in two parts that the editor lays out: a fast part (48 KB, internal RAM, starts with the cells)
and a big part (buffers and large DaisySP objects). `-DNG_POOL_SDRAM` (Makefile `C_DEFS`) puts the big part in SDRAM (all of it minus a
4 MB reserve for `DSY_SDRAM_BSS`, ≈ 60 MB). Without it, the build will not fit in internal RAM.

## Important gotchas

- **Do not** use both the raw-byte path and `midi_handle()` / `MidiSimple::read()`. Messages would arrive twice, and `MidiSimple::read()` handles running status
  less well. `midi_handle()` is currently unused and stays only as a reference.
- `MidiSimple::Received::type` already holds the full status nibble (0x80..0xE0): status = `type | channel`, d1/d2 = `data[1]`/`data[2]`.
- `MidiSimple::dma_rx_buffer` is a single static buffer, defined once in `MidiSimple.cpp` with `DMA_BUFFER_MEM_SECTION`
  (D2 SRAM, `0x30004000`). DMA buffers must not be in DTCM. There is only one buffer, so use only one `MidiSimple` instance.

## Local files

- `main.cpp`: app (see above).
- `bootloader.py`: used by `make flash`. Sends `0x00 "DXC-BOOTLOADER" 0x00` to the Daisy's USB port (VID/PID 0483:5740). `BootCheck()` in `main.cpp`
  recognises it (an invalid COBS frame, so the editor never sends it) and calls `System::ResetToBootloader(DAISY_INFINITE_TIMEOUT)`.
  This is deliberately outside DaisyVizz. It fails if the editor has the port open. Its `send()` is shared with `boottest.py`.
- `boottest.py reset N` / `boottest.py flash N`: restarts the Daisy N times (`0x00 "DXC-RESET" 0x00` = like the RESET button, or
  `make flash`) and checks that the port opens and answers PING each time. Stops at the first failure (then press RESET).
- `bench/`: benchmark firmware for the NodeGraph interpreter. `python bench/run.py` (editor closed) builds and flashes it, prints cycles
  per instruction per sample for test patches (`gen_patches.py`: 100× `+`, 100× `phasor`, 24× `ladder`, patch.json) and for a block-execution
  prototype, then flashes the normal firmware back (`--keep` leaves the benchmark on). `--ops`: a chain of 16 per audio node type
  instead (block and island), to measure the execution core per type. `pong.json` is the Daisy's PONG for the compiler;
  delete it to fetch a fresh one (normal firmware must be running). Results are in DaisyVizz `DESIGN.md`.
- `patch.json`: a patch saved by the editor (format `version: 2`, nodes with `uid/type/args/pos`). Load it in the editor. It is not used in the build.

## Conventions

- Code comments and the DaisyVizz docs are in **Dutch**. Follow that when editing existing comments.
- Large commented-out blocks in `main.cpp` (old MIDI handling, NRPN, LED SysEx) are intentional references. Don't remove them unless asked.
- Sibling projects in `../` (`MchMother`, `MchMother_efx`, `seed_mch_midi`, ...) use the same board. They still have their own older `Midi.h`/`JasonDSP.h` copies (without the running-status fixes) and are useful for comparison.
