# DaisyMultichannel

Firmware projects for the Daisy Seed (STM32H750) on multichannel boards such as the **DXC Mother**
(SAI2 8-channel TDM: 2x ADAU1979 ADC, AK4438 DAC).

## Clone

```sh
git clone https://github.com/JaysonDirkz/DaisyMultichannel.git
cd DaisyMultichannel
git submodule update --init
cd libDaisy
git submodule update --init --depth 1 Drivers/STM32H7xx_HAL_Driver Drivers/CMSIS-Device/ST/STM32H7xx Drivers/CMSIS_5 Drivers/CMSIS-DSP Middlewares/ST/STM32_USB_Device_Library
```

The last step is needed since libDaisy v9: the HAL, CMSIS and USB device library of ST and Arm are submodules of libDaisy now.

## Layout

| Folder | What |
|---|---|
| `libDaisy/` | submodule: [JaysonDirkz/libDaisy](https://github.com/JaysonDirkz/libDaisy), branch `TDM_multichannel_audio` (libDaisy v9 with SAI2 TDM, DXC Mother board support, `MidiSimple`). Plain Electro-Smith libDaisy does **not** build these projects |
| `DaisySP/` | submodule: [electro-smith/DaisySP](https://github.com/electro-smith/DaisySP) |
| `JasonDSP/` | submodule: [JaysonDirkz/JasonDSP](https://github.com/JaysonDirkz/JasonDSP), header-only DSP helpers |
| `Direk/` | submodule: [JaysonDirkz/Direk](https://github.com/JaysonDirkz/Direk), live-patchable node graph + PC editor |
| `projects/` | the projects; each one is a folder with its own `Makefile` and `.vscode/` |

`projects/seed_mch_node` is the Direk firmware for the DXC Mother (10 audio in/out, UART MIDI, patch on QSPI);
see its `CLAUDE.md`.

## Build

Needs the [Daisy Toolchain](https://github.com/electro-smith/DaisyWiki/wiki/1.-Setting-Up-Your-Development-Environment).

```sh
make -C libDaisy
make -C DaisySP
cd projects/seed_mch_node
make                # build/main.bin
make program-dfu    # flash over USB (hold BOOT, press RESET)
```

The projects use `../../libDaisy` etc., so they have to stay two folders deep (`projects/<project>`).
