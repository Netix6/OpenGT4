# OpenGT4

Open firmware for the Simagic GT4 steering wheel, and a SimHub plugin that sets it up and updates it.

Simagic's firmware is closed: nobody can change what the wheel does, and over USB its button LEDs can't be driven. OpenGT4 replaces it with open firmware that turns the wheel into a plain USB controller. It works on any wheelbase, as long as USB reaches the wheel: a cable, or a quick release with USB passthrough.

- No driver and no Simagic software: Windows sees a standard controller, read 1000 times per second (250 with Simagic's firmware).
- Progressive bottom paddles, with a dual clutch and a bite point.
- Button LEDs driven by SimHub, and colors that stay when SimHub is closed.
- A second layer of buttons, and a keyboard mode on the rear switch.
- Calibration and settings saved on the wheel.

Simagic's bootloader stays in the wheel, so you can go back to the Simagic firmware at any time. OpenGT4 is not made by or affiliated with Simagic. Use it at your own risk.

Tested on a GT4-C, the carbon version, with four paddles. Wheels with only the two top paddles: not tested yet.

## Planned

- Wireless over 2.4 GHz, with the radio already on the wheel's board.
- Wheel profiles, to switch between several sets of settings.

## Guides

- [Install](docs/install.md): the SimHub plugin, then the firmware
- [Using the wheel](docs/using-the-wheel.md): rear switch, Mode 1 keys, calibration, dual clutch, LEDs
- [Back to Simagic](docs/back-to-simagic.md): the Simagic firmware, and the rescue combination if the wheel stops working
- [Hardware](docs/hardware.md): board map, USB through the quick release, ST-Link port

## Build

Tools, on Windows:

- Arm GNU Toolchain (`winget install -e --id Arm.GnuArmEmbeddedToolchain`)
- GNU make (`winget install -e --id ezwinports.make`)
- zig, used as the C compiler for the PC (`pip install ziglang`)
- SimHub installed, for the plugin: the build references its DLLs. The C# compiler comes with Windows (.NET Framework 4).

```
make          # build/gt4.bin, the firmware to pick in the GT4 tab
make plugin   # build/plugin/OpenGT4.dll
make clean
```

Tool paths go in a `local.mk` file next to the Makefile (not tracked by git), for example:

```
HOSTCC := C:/Users/me/.venvs/zig/Scripts/python.exe -m ziglang cc
SIMHUB := D:/SimHub
```

Any compiler warning stops the build (`-Werror`).

## Where it writes in flash

| Address | Content | Written by |
|---|---|---|
| 0x08000000-0x08004FFF | Simagic USB bootloader | never |
| 0x08007800 | flag page the bootloader reads (magic word 0x12345678 at 0x08007820) | the firmware, to switch to update mode or to restore the magic word |
| 0x08008000-0x0801DFFF | OpenGT4 firmware | the bootloader, during an update |
| 0x0801E800 | Simagic firmware settings | never |
| 0x0807B800-0x0807F7FF | stored LED colors | the firmware, on a plugin command |
| 0x0807F800 | calibration, bite point and Mode 1 keys | the firmware, on a plugin command or when a bite point setting ends with a new value |

The firmware rewrites the magic word only once the PC has configured USB, so a firmware that crashes before that leaves the wheel in update mode, ready for another update.

## USB IDs

VID 0x1209 (pid.codes), PID 0x0001: the pid.codes test PID, used until OpenGT4 gets its own.

## Repository

- `src/`: the firmware
- `docs/`: the guides above
- `simhub/`: the SimHub plugin (`simhub/plugin/`), its device definition and the wheel drawing
- `ld/n32g455re.ld`: linker script, adapted from Nations'
- `lib/nations/`: Nations' library for the N32G45x, unmodified (see `lib/nations/PROVENANCE.md`)
- `tools/fw_trailer.c`: adds to `gt4.bin` the "OGT4" trailer and CRC-32 that the plugin checks before any update

Simagic's original firmware is not in this repository.

## License

MIT, see `LICENSE`. The files in `lib/nations/` keep Nations' license, written at the top of each file.
