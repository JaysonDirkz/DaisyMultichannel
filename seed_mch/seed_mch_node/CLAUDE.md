# CLAUDE.md

Firmware for a Daisy Seed (STM32H750) on the **DXC Mother** multichannel board. It runs a live-patchable
node graph (`ng::NodeGraph`, from `../../nodegui`) that a PC editor edits over USB-CDC, with UART MIDI in and out
and the patch saved to QSPI flash.

## Build / flash

From this directory (Git Bash or the VS Code tasks in `.vscode/tasks.json`):

```sh
make clean; make              # -> build/main.elf / main.bin
make program-dfu              # flash over USB (DFU mode: hold BOOT, press RESET)
make program                  # flash via ST-Link (openocd)
DEBUG=1 make                  # debug build
```

- libDaisy and DaisySP must be built first (`make` in `../../libDaisy` and `../../DaisySP`, or the task `build_all`).
- Debugging: `.vscode/launch.json` (Cortex-Debug, ST-Link/openocd) loads `build/main.elf`. Its pre-launch task is
  `build_all_debug`.
- There are no unit tests here. NodeGraph's own tests are in `../../nodegui/test/`.

## Dependencies (outside this folder)

| What | Where | Notes |
|---|---|---|
| libDaisy (**modified fork**) | `../../libDaisy` | Branch `mch_audio`: SAI2 TDM support and two SAIs combined in one audio callback (`src/hid/audio.cpp`) |
| Board support `DaisyDxcMother` | `../../libDaisy/src/daisy_dxc_mother.h` | Seed init, I2C codec register tables, SAI2 8-ch TDM config |
| NodeGraph engine | `../../nodegui/daisy/NodeGraph/` | `NodeGraph.cpp` compiled via the Makefile; `ng_types.h` is **generated** |
| Node definitions | `../../nodegui/shared/nodes.json` | Single source of truth; regenerate with `python3 tools/gen_header.py` (in `nodegui/`) |
| PC editor | `../../nodegui/pc/editor.py` | Dear PyGui; `pip install dearpygui pyserial` |
| Node reference | `../../nodegui/NODES.md`, `../../nodegui/daisy/README.md` | Full node list and integration API |

`nodegui/` is part of this repo (on branch `mch_audio`); changes to `NodeGraph.*` affect this firmware directly.

## Hardware / audio layout

- `DaisyDxcMother::Init()` sets up SAI2 at 48 kHz, 32 bit, **8-ch TDM** (A = RX from 2× ADAU1979 ADC, B = TX to the AK4438 DAC;
  pins D24–D28). The codecs are configured over I2C (D11/D12). `StartAudio()` calls `codec.Init_2()` **after** audio starts,
  because the ADAU1979 PLL needs the clocks to lock.
- Audio callback channels: `in/out[0..1]` = onboard Seed codec (SAI1), `in/out[2..9]` = DXC Mother codecs (SAI2).
  That gives 10 in and 10 out, which matches NodeGraph's `io.adc`/`io.dac` = 10 in `nodes.json`. If you change the channel count,
  change both.
- Block size 48, sample rate 48 kHz (`BS`, `SR`/`FSR` in `main.cpp`).
- MIDI: UART5, TX = D6, RX = D5. On a successful init it sends SysEx `F0 'DXCinit' F7`.
- The LED blinks at 1 Hz as a heartbeat (`led_process`).

## Runtime architecture (`main.cpp`)

**Audio interrupt:** `AudioCallback` only calls `graph.process(in, out, size)`. Nothing else may run there.

**Main loop**, in order:
1. Raw MIDI bytes: drain `midi_simple.ring_receive` (filled by the UART DMA idle callback `rx_idle_callback`)
   and send them to `graph.midiIn(raw, n)`. NodeGraph's parser handles running status, realtime bytes and sysex.
2. `midi_simple.process()`: since the RX ring is already empty, this effectively only sends one TX byte per loop.
3. USB-CDC bytes from the editor: `UsbRx` (interrupt) writes to the `rxBuf` ring (4 KB), and the loop sends each byte to `graph.feed()`.
4. `graph.midiOut()` sends messages to `midi_simple.send()` (2 bytes for 0xC0/0xD0, otherwise 3).
5. `graph.poll(now)` sends values, dumps, saves and stats to the editor.

**Persistence:** `PersistentStorage<Saved>` on QSPI. `graph.setSaver(SaveBlob)` stores the serialized blob (`ng::kBlobMax`).
At boot, `graph.deserialize()` restores it before audio starts. `static Saved defaults` is static on purpose (≈18 kB, too big for the stack).

**Memory:** `-DNG_POOL_SDRAM` (Makefile `C_DEFS`) puts NodeGraph's 4 MB buffer pool (`buffer`/`read`/`write` nodes) in SDRAM.
Without it, the build will not fit in internal RAM.

## Important gotchas

- **Do not** use both the raw-byte path and `midi_handle()` / `Midi::read()`. Messages would arrive twice, and `Midi::read()` handles running status
  less well. `midi_handle()` is currently unused and stays only as a reference.
- `Midi::Received::type` already holds the full status nibble (0x80..0xE0): status = `type | channel`, d1/d2 = `data[1]`/`data[2]`.
- `dma_rx_buffer` (in `Midi.h`) lives in `DMA_BUFFER_MEM_SECTION`. DMA buffers must not be in DTCM.
- `Midi.h` defines `dma_rx_buffer` as a `static` at file scope. Include it in **one** translation unit only.

## Local files

- `main.cpp`: app (see above).
- `Midi.h`: UART MIDI driver: DMA circular RX into a ring buffer, TX ring buffer sent one byte per `process()`, plus send helpers
  (`sendChannel`, `sendSystem`, `sendSysEx`) with validation.
- `UartTxFifo.h`: older TX FIFO, no longer used (the code that used it is commented out).
- `JasonDSP.h`: small header-only helpers (`Change`, `Clock`, `Slide`, `Lowpass`, `wrap`, `dbtoa`, ...). Copies of it exist in
  sibling projects (`../MchMother`, ...). These copies are not shared, so keep them in sync by hand if that matters.
- `patch.json`: a patch saved by the editor (format `version: 2`, nodes with `uid/type/args/pos`). Load it in the editor. It is not used in the build.

## Conventions

- Code comments and the nodegui docs are in **Dutch**. Follow that when editing existing comments.
- Large commented-out blocks in `main.cpp` (old MIDI handling, NRPN, LED SysEx) are intentional references. Don't remove them unless asked.
- Sibling projects in `../` (`MchMother`, `MchMother_efx`, `seed_mch_midi`, ...) use the same board and similar `Midi.h` copies, so they are useful for comparison.
