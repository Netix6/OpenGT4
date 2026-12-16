# OpenGT4

Open firmware for the Simagic GT4-C steering wheel (Nations N32G455 MCU), and a SimHub plugin that sets it up and updates it over USB.

The firmware runs behind Simagic's own USB bootloader, which stays in the wheel. You can go back to the Simagic firmware at any time with SimPro or Simagic's All Wheel Updater. OpenGT4 is not made by or affiliated with Simagic. Use it at your own risk.

## What the wheel does

- One USB device for Windows and SimHub: the bottom paddles are axes, the top paddles and every other control are buttons.
- The rear switch picks what the controls send. SET: buttons 1 to 32. Mode 2: the same controls as buttons 33 to 64. Mode 1: the keyboard keys you pick in the plugin; controls without a key stay controller buttons, and the top paddles always shift gears.
- A dual clutch on the Y axis, with a bite point you set on the wheel: hold the right knob for 3 s, then turn it; press the knob again, or wait 5 s, to save. The plugin has a slider for it too.
- Paddle calibration from a wizard in the plugin, with a deadzone at each end of the bottom paddles, saved on the wheel. Without a saved calibration, the wheel calibrates itself at power-up.
- SimHub drives the button LEDs with its standard HID LED protocol. When SimHub is closed, the wheel plays colors you stored from SimHub (a loop of up to 12 s), or a soft white.

## Install

1. Close SimHub, copy `Gt4Volant.dll` into SimHub's folder (`C:\Program Files (x86)\SimHub` by default), then start SimHub. The plugin installs the OpenGT4 device definition.
2. Restart SimHub once more so it reads the definition, then add the wheel: Devices, Add device, OpenGT4.
3. Close SimPro. On the wheel's device page, open the **GT4** tab, click **Update firmware…** and pick `gt4.bin`. This works from the Simagic firmware too. Keep the wheel plugged in while it writes, about 10 s. If the update stops halfway, the wheel stays in update mode: unplug it, plug it back in, then update again.

To go back to Simagic, click **Back to Simagic firmware** in the same tab. The wheel switches to update mode (GT4BOOT); then SimPro or the All Wheel Updater puts the Simagic firmware back.

## If the wheel stops working

Hold button 4 and the right funky up while plugging the wheel in, for 2 s. The wheel goes into update mode and **stays there, even after a replug, until you flash a firmware again**: OpenGT4 from the GT4 tab, or Simagic's with SimPro.

## Build

Tools, on Windows:

- Arm GNU Toolchain (`winget install -e --id Arm.GnuArmEmbeddedToolchain`)
- GNU make (`winget install -e --id ezwinports.make`)
- zig, used as the C compiler for the PC (`pip install ziglang`)
- SimHub installed, for the plugin: the build references its DLLs. The C# compiler comes with Windows (.NET Framework 4).

```
make          # build/gt4.bin, the firmware to pick in the GT4 tab
make plugin   # build/plugin/Gt4Volant.dll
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
- `simhub/`: the SimHub plugin (`simhub/plugin/`), its device definition and the wheel drawing
- `ld/n32g455re.ld`: linker script, adapted from Nations'
- `lib/nations/`: Nations' library for the N32G45x, unmodified (see `lib/nations/PROVENANCE.md`)
- `tools/fw_trailer.c`: adds to `gt4.bin` the "OGT4" trailer and CRC-32 that the plugin checks before any update

Simagic's original firmware is not in this repository.

## License

MIT, see `LICENSE`. The files in `lib/nations/` keep Nations' license, written at the top of each file.
