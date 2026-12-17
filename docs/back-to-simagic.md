# Back to Simagic

OpenGT4 runs behind Simagic's own USB bootloader and never erases it, so the Simagic firmware can always go back on.

## From the GT4 tab

1. In SimHub, open the wheel's **GT4** tab and click **Back to Simagic firmware**.
2. The wheel switches to update mode (it shows up as GT4BOOT).
3. Open SimPro or Simagic's All Wheel Updater: it puts the Simagic firmware back.

## If the wheel stops working

Hold button 4 and the right funky up while plugging the wheel in, for 2 s.

The wheel goes into update mode and **stays there, even after a replug, until you flash a firmware again**: OpenGT4 from the GT4 tab, or Simagic's with SimPro.

## If even that fails

The board has an SWD port for an ST-Link: see [hardware](hardware.md#st-link-p1).
