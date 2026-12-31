# Ower's Bitterpanda x controller

[Türkçe](README.md) | **English**

An ELF payload that lets you use third-party controllers on a jailbroken PS5 **as if they were a DualSense**. They connect to the PS5's own Bluetooth or to USB. Games need no patching.

<img src="docs/img/panel-en.png" width="640" alt="Pairing and connected screens">

*The real panel, captured on a computer with a simulated controller.*

**Download version: 0.6.0-panel6.** The source in this repository belongs to a newer version and does not build this exact ELF.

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

Over Bluetooth: Xbox, DualShock 4, DualShock 3, the Switch family, 8BitDo and other HID gamepads. This version has no vibration for USB controllers, no Twin USB support and no vibration strength setting.

## What has been tested

The project has been run on a real PS5 (firmware 14.42) with an Xbox controller, but there is no separate test record for this exact file. Most other controllers are untested. Please open an issue if something fails.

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
