# Using the wheel

Everything below is set in the wheel's **GT4** tab in SimHub and saved on the wheel, so it stays the same on another PC or without SimHub.

![The GT4 tab in SimHub: shortcuts on the wheel, live wheel drawing, Mode 1 keys, clutch, colors without SimHub, paddle calibration and firmware update](plugin-gt4-tab.png)

## Rear switch

| Position | What the controls send |
|---|---|
| SET | controller buttons 1 to 32 |
| Mode 2 | the same controls as buttons 33 to 64 |
| Mode 1 | the keyboard keys you pick in the GT4 tab |

In Mode 1, a control with a key types that key instead of acting as a controller button. Controls without a key stay controller buttons, and the top paddles always shift gears. To pick a key, click a control on the wheel drawing (or pick it in the list), click **Set key…**, then press the key. Knob turns are only in the list.

## Paddles

The top paddles are buttons 13 (right) and 14 (left). The bottom paddles are axes: Z (right) and Rx (left), plus Y for the dual clutch.

### Calibration

Click **Calibrate…** and follow the steps: let go of all the paddles, pull each bottom paddle all the way, then click each top paddle. Click **Save the calibration** to keep it on the wheel.

Each bottom paddle has a deadzone at rest and at full pull, set with its slider. Without a saved calibration, the wheel calibrates itself at power-up.

### Dual clutch

The Y axis combines both bottom paddles with a bite point: Y is the higher of the less-pulled paddle and the more-pulled paddle times the bite point. For a launch, pull both, then let go of one: Y drops to the bite point.

Set the bite point on the wheel: hold the right knob for 3 s, then turn it. The LEDs show the value. Press the knob again, or wait 5 s, to save. The GT4 tab has a slider for it too.

## LEDs

SimHub drives the button LEDs: set your effects in SimHub's LEDs tab, as for any SimHub device.

When SimHub is closed, the wheel glows soft white, or plays colors you stored: run an effect in SimHub, then click **Store current colors**. The wheel keeps a loop of up to 12 s. Effects that follow the game, like RPM or flags, need SimHub. **Back to soft white** removes the stored colors.
