# Ower's Bitterpanda x controller

[Türkçe](README.md) | **English**

An ELF payload that lets you use third-party controllers on a jailbroken PS5 **as if they were a DualSense**. They connect to the PS5's own Bluetooth or to USB. Games need no patching.

<img src="docs/img/panel-en.png" width="640" alt="Pairing and connected screens">

*The real panel, captured on a computer with a simulated controller.*

**Latest version: 0.6.0-panel27.** [Version history and older builds](CHANGELOG.md#version-history). Open source (GPL-3.0).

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

## Features

- Vibration with a strength setting
- Per-controller button remapping
- Battery level in the panel and in PS5 notifications (only for pads that report it)

## Screenshots of the latest version

**[Connection steps for each controller, with pictures](docs/CONNECT.md)**

<img src="docs/img/panel27-en.png" alt="panel27">

*The latest panel, captured on a computer with a simulated Xbox pad; the battery value is a sample.*

## What has been tested

**Working on a real PS5 (firmware 14.42): Xbox, Nintendo Switch, PlayStation 4 and DualSense controllers.**

Bluetooth vibration is also confirmed for Xbox and PS4 pads. Xbox pads show a battery percentage; its accuracy is not yet checked. Other controllers and most features have not been tried on real hardware. Please open an issue if something fails.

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

Adapted from [AnyController](https://github.com/wouhliss/AnyController) ([original readme](docs/ANYCONTROLLER.md)). PS5 vibration translation builds on the [octet](https://github.com/sub0x00001/octet) change and cemitoc's OmniPad CE work. Other sources are in [NOTICE](src/bluetooth/NOTICE.md).

GPL-3.0, see [LICENSE](LICENSE). Not affiliated with Sony, Nintendo or Microsoft.
