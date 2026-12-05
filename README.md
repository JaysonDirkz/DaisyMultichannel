# DaisyMultichannel

Firmware projects for the Daisy Seed (STM32H750) on multichannel boards such as the **DXC Mother**
(SAI2 8-channel TDM: 2x ADAU1979 ADC, AK4438 DAC).

## Clone

```sh
git clone https://github.com/JaysonDirkz/DaisyMultichannel.git
cd DaisyMultichannel
git submodule update --init
```

## Layout

| Folder | What |
|---|---|
| `libDaisy/` | submodule: [JaysonDirkz/libDaisy](https://github.com/JaysonDirkz/libDaisy), branch `TDM_multichannel_audio` (SAI2 TDM, DXC Mother board support, `MidiSimple`). Plain Electro-Smith libDaisy does **not** build these projects |
| `DaisySP/` | submodule: [electro-smith/DaisySP](https://github.com/electro-smith/DaisySP) |
| `JasonDSP/` | submodule: [JaysonDirkz/JasonDSP](https://github.com/JaysonDirkz/JasonDSP), header-only DSP helpers |
| `DaisyVizz/` | submodule: [JaysonDirkz/DaisyVizz](https://github.com/JaysonDirkz/DaisyVizz), live-patchable node graph + PC editor |
| `seed_mch/` | the projects; each one is a folder with its own `Makefile` and `.vscode/` |

`seed_mch/seed_mch_node` is the DaisyVizz firmware for the DXC Mother (10 audio in/out, UART MIDI, patch on QSPI);
see its `CLAUDE.md`.

## Build

Needs the [Daisy Toolchain](https://github.com/electro-smith/DaisyWiki/wiki/1.-Setting-Up-Your-Development-Environment).

```sh
make -C libDaisy
make -C DaisySP
cd seed_mch/seed_mch_node
make                # build/main.bin
make program-dfu    # flash over USB (hold BOOT, press RESET)
```

The projects use `../../libDaisy` etc., so they have to stay two folders deep (`seed_mch/<project>`).
