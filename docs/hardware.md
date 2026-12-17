# Hardware

The back of the GT4-C board, wheel opened:

![GT4-C board with its main parts, the ST-Link port and the USB pads](board.jpg)

## USB through the quick release

To run USB through your quick release instead of the mini-USB cable, solder four wires on the pads next to the mini-USB:

| Pad | Signal | Usual USB wire color |
|---|---|---|
| L | D− | white |
| H | D+ | green |
| GND | ground | black |
| VCC | 5 V | red |

- These pads are wired to the mini-USB connector: use either the mini-USB or the quick release wires, never both at once.
- L and H are also the CAN bus of the stock firmware. OpenGT4 keeps the CAN chip (VP230) in standby, so they carry USB only.
- Keep D+ and D− twisted together and as short as you can.
- P8, in the middle of the board, is where a Simagic base feeds 5 V through the quick release (left pin ground, right pin 5 V). Whether it is the same 5 V as the VCC pad has not been checked yet: power the wheel from one source only.

## ST-Link (P1)

P1 is an SWD port, for an ST-Link or another SWD probe. Hole 1 is the one in its own square on the silkscreen.

| Hole | Signal |
|---|---|
| 1 | 3.3 V |
| 2 | SWDIO |
| 3 | SWCLK |
| 4 | GND |

You only need it if the wheel no longer answers over USB, even with the rescue combination ([back to Simagic](back-to-simagic.md)). Either power the wheel from USB and leave hole 1 unconnected, or power it from the probe's 3.3 V with USB unplugged.

The firmware sits at 0x08008000, behind Simagic's bootloader (0x08000000). If the bootloader itself gets erased, putting it back needs a backup of the original firmware, which this project does not provide.
