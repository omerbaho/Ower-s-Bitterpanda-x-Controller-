# Ower's Bitterpanda x controller: Xbox controller, Bluetooth headphones, keyboard, mouse and wheel on PS5

[Türkçe](README.md) | **English** | [Website](https://omerbaho.github.io/Ower-s-Bitterpanda-x-Controller-/README.en.html)

A free ELF payload that lets you use Xbox, Switch, PS4, 8BitDo and other controllers on a jailbroken PS5 **as if they were a DualSense**, and connects Bluetooth headphones, keyboards, mice and wheels. They connect to the PS5's own Bluetooth or to USB. Game files need no patching.

<img src="docs/img/panel-en.png" width="640" alt="Pairing, connected and headphones screens">

*The real panel, captured on a computer with simulated devices.*

**Latest version: 0.6.0-panel56.** [Version history and older builds](CHANGELOG.md#version-history). Open source (GPL-3.0).

The controller speaker and the trigger fix were tried on a real PS5 with Astro Bot, and Bluetooth headphones work on a real PS5 too. panel56 itself and the other new features were only simulated. If it gives you trouble, go back to [panel27](versions/panel27/Owers-Bitterpanda-x-controller-panel27.elf).

## How it works

<img src="docs/img/how-it-works.svg" width="560" alt="Flow from controller to payload, virtual DualSense and PS5">

1. The payload reads your controller over Bluetooth or USB.
2. It registers a virtual DualSense with the PS5 and passes your input to it.
3. It turns the game's vibration into speeds for the controller's two motors. PS5 games send vibration as audio, so fine textures won't feel the same.

## Setup

1. [Download the payload](dist/Owers-Bitterpanda-x-controller.elf).
2. Send it to the ELF loader on your PS5 (port 9021).
3. Open the tile in Media, or `http://PS5_IP:8095` from a browser on the same network.
4. Put the controller in pairing mode, or plug it into USB.
5. Pick your user on the PS5.

## Supported controllers

Bluetooth: Xbox, DualShock 4, DualShock 3, DualSense, the Switch family, Wii, 8BitDo and other HID gamepads. USB: Xbox, DS4, DS3, Switch, Twin USB, PS2 adapters and many generic pads or 2.4 GHz dongles.

Not supported: Xbox 360 wireless receiver, Xbox One wireless adapter, Joy-Con over USB.

## Keyboard, mouse and racing wheels

<img src="docs/img/kediler.png" width="640" alt="Two cats with headphones, a keyboard, a mouse and a wheel">

All of these are off until you switch them on in the panel.

- **Keyboard and mouse:** over USB, Bluetooth, or from a computer on the same network. The game that runs is recognised and the keys of its PC version load by themselves. Over 60 sets are ready; a game without one borrows from a similar game (Ghost of Yōtei starts with the keys of Ghost of Tsushima).
- **Key card:** open the panel on your phone to see the keys of the game you are playing.
- **One key for several buttons:** for example, V on the keyboard presses L3 and R3 together.
- **Racing wheels (USB):** Logitech, Thrustmaster, Fanatec, Moza, Hori and others. A wheel plays along with a controller connected through this program: pressing the gas starts driving, walking with the left stick ends it. [List of models](docs/WHEELS.md).
- **GTA VI:** a 1:1 mouse, and keys that change by themselves in vehicles. It writes to the game's memory. Use it in single player only; online it can get your account banned.

<p>
<img src="docs/img/panel40/kart-en.png" width="32%" alt="Key card of the game">
<img src="docs/img/panel40/birlesik-en.png" width="32%" alt="One key for several buttons">
<img src="docs/img/panel40/direksiyon-en.png" width="32%" alt="Racing wheel">
</p>

<img src="docs/img/panel40/pc-en.png" width="640" alt="The page on the computer">

*The real panel; the connected devices and values are samples.* **[All screenshots](docs/SCREENSHOTS.md)**

## Headphones

- **Bluetooth headphones:** put them in pairing mode and tap "Find headphones" in the panel.
- **With a controller:** connect the controller first, then the headphones. To connect one while sound plays, press "Make way for the DualSense" in the panel first.
- 3.5 mm headphones in a controller: DualShock 4 by cable and Bluetooth, Xbox and Switch 2 Pro by USB cable only. An Xbox controller carries no sound over Bluetooth.
- An option to try USB headphones that the PS5 does not play to by itself.
- Known limit: with a DualSense on Bluetooth, vibration in PS5 games can break up the headphones' sound. Use the DualSense on its cable.
- The battery shows in the panel if the headphones report it.
- With the controller speaker playing too, the sound can have short breaks.
- The TV keeps playing, there is no microphone, and Bluetooth sound is a little late.

<p>
<img src="docs/img/panel40/kulaklik-en.png" width="32%" alt="Headphones">
<img src="docs/img/panel40/kulaklik-kol-en.png" width="32%" alt="Headphones in a controller, USB headphones">
</p>

## Controller speaker, triggers and gyro

- **Controller speaker (DualShock 4):** what a game sends to the DualSense's speaker plays on the controller. The panel can also send the whole game sound. Tried with Astro Bot, other games have not been tried yet.
- **Astro Bot's frog gloves:** the punch works with controllers that have no adaptive triggers.
- **Gyro:** motion sensors of the DualShock 4, DualSense, Switch Pro, Joy-Con and others reach PS5 games.

> **Warning:** the controller speaker and the trigger fix change the running game's memory. Before you play online, choose In which games → **Astro only** in the panel and restart the game. Otherwise your account could be banned.

## Features

- Vibration with a strength setting
- Per-controller button remapping
- **Extra buttons (M1, M2, paddles):** give each one or several PS5 buttons, such as M1 = triangle + square. Xbox Elite 1 and 2, DualSense Edge, Switch 2 Pro, Joy-Con SL/SR and some 8BitDo, Flydigi and GameSir controllers are known. For others there is **Teach an extra button** in the panel, over Bluetooth too.
- Battery level in the panel and in PS5 notifications (only for pads that report it)

<p>
<img src="docs/img/panel40/tus-ayarlama-en.png" width="32%" alt="Button mapping">
<img src="docs/img/panel40/ek-tus-en.png" width="32%" alt="Extra buttons">
</p>

*To teach an extra button: Change buttons, Teach an extra button, let go of the controller, press the extra button 3 times. If it only imitates another button, first give it two buttons in the controller's own settings (such as Select + L3).*

## Controller screen

**[Connection steps for each controller, with pictures](docs/CONNECT.md)**

<p>
<img src="docs/img/panel40/arama-en.png" width="32%" alt="Connecting over Bluetooth">
<img src="docs/img/panel40/kol-en.png" width="32%" alt="Controller connected">
<img src="docs/img/panel40/kod-en.png" width="32%" alt="Code for a Bluetooth keyboard">
</p>

*panel40, captured on a computer with simulated devices. The battery value and the code are samples.*

## What has been tested

**Working on a real PS5 (firmware 14.42): Xbox, Nintendo Switch, PlayStation 4 and DualSense controllers.**

Bluetooth vibration is also confirmed for Xbox and PS4 pads. Xbox pads show a battery percentage; its accuracy is not yet checked. Other controllers, extra buttons, keyboards, mice, wheels and the GTA VI part were only tested in simulation on a computer, not on real hardware. Please open an issue if something fails.

## Frequently asked questions

### How do I use an Xbox controller on a PS5?

On a jailbroken PS5, this payload connects it directly over Bluetooth or a USB cable. Send the payload to your ELF loader, pick Xbox in the panel and put the controller in pairing mode. The PS5 sees a DualSense, and game vibration works too. It does not run on a PS5 without a jailbreak; there you need a separate USB adapter.

### How do I connect Bluetooth headphones to a PS5?

The PS5 does not normally support Bluetooth headphones. On a jailbroken PS5, tap "Find headphones" in this payload's panel. It is meant for headphones with standard Bluetooth audio (A2DP, SBC), AirPods included. This came with panel34 and works on a real PS5.

### Do Switch, PS4 or 8BitDo controllers work on a PS5?

On a jailbroken PS5, yes. Nintendo Switch and PS4 (DualShock 4) controllers were tried on a real PS5. 8BitDo, DualShock 3, Wii and others were only tested in simulation.

### Can I use a keyboard, mouse or racing wheel on a PS5?

This payload makes USB and Bluetooth keyboards and mice, and USB wheels, look like a DualSense, so they can be used in games without keyboard support. Not tried on real hardware yet.

### Which PS5 firmware do I need?

A jailbroken PS5 that runs an ELF loader. Tried on 14.42.

## Building

Needs [ps5-payload-dev/sdk](https://github.com/ps5-payload-dev/sdk).

```bash
export PS5_PAYLOAD_SDK=/path/to/sdk
make
```

## Support

The program is free and support is optional. [Support me on Kreosus](https://kreosus.com/bos7873228) or scan the QR code with your phone.

<a href="https://kreosus.com/bos7873228"><img src="docs/img/kreosus-qr.png" width="220" alt="QR code for the Kreosus support page"></a>

From outside Turkey you can also use [Buy Me a Coffee](https://buymeacoffee.com/omerbaho):

<a href="https://buymeacoffee.com/omerbaho"><img src="docs/img/buymeacoffee-qr.png" width="220" alt="QR code for the Buy Me a Coffee page"></a>

## Credits and license

Adapted from [AnyController](https://github.com/wouhliss/AnyController) ([original readme](docs/ANYCONTROLLER.md)). PS5 vibration translation builds on the [octet](https://github.com/sub0x00001/octet) change and cemitoc's OmniPad CE work. Keyboard, mouse and wheel support is based on coru182's [PS5 Control Hub](https://github.com/coru182/PS5-Control-Hub), the GTA VI part on soldsawn's [ps5-gta6-rawaim](https://github.com/soldsawn/ps5-gta6-rawaim). Other sources: [Bluetooth](src/bluetooth/NOTICE.md), [keyboard and mouse](src/hub/NOTICE.md), [wheels](src/controllers/NOTICE.md).

GPL-3.0, see [LICENSE](LICENSE). Not affiliated with Sony, Nintendo or Microsoft.
