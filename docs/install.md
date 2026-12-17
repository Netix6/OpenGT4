# Install

You need SimHub on Windows, the wheel plugged in over USB, and two files: `OpenGT4.dll` (the SimHub plugin) and `gt4.bin` (the firmware). Get them from the [Releases page](https://github.com/Netix6/OpenGT4/releases), or build them as described in the [README](../README.md#build).

## 1. Plugin

1. Close SimHub.
2. Copy `OpenGT4.dll` into SimHub's folder (`C:\Program Files (x86)\SimHub` by default).
3. Start SimHub. The plugin installs the OpenGT4 device definition.
4. Restart SimHub once more so it reads the definition.

## 2. Wheel in SimHub

Devices, Add device, OpenGT4. The wheel's device page now has a **GT4** tab ([what it looks like](using-the-wheel.md)).

## 3. Firmware

1. Close SimPro: the plugin refuses to write while it is open.
2. In the **GT4** tab, click **Update firmware…** and pick `gt4.bin`. This works from the Simagic firmware too.
3. Keep the wheel plugged in while it writes, about 10 s.

If the update stops halfway, the wheel stays in update mode: unplug it, plug it back in, then update again.

Windows then sees a new controller named OpenGT4: games may ask you to set your bindings again once.

Next: [using the wheel](using-the-wheel.md). To undo all this: [back to Simagic](back-to-simagic.md).
