# Bluetooth host

These files are not original to AnyController. They are copied under
GPL-3.0-or-later. Changes made in December 2026 are marked `AnyController`:

- controllers are switched off, not just let go, when they are disconnected;
- a left and a right Joy-Con can be read as halves of one controller, and the
  Nintendo Switch Online pads each have their own button layout;
- Switch 2 controllers are supported (`ns2.c` is AnyController's own, and the
  parsers for them in `profiles.c`);
- searches repeat in short bursts instead of one pairing window;
- event and ACL reads are kept only while they are needed, and events are read
  whole, so that the system gets the events of its own controllers;
- a read that was started is never cancelled, which would also end the system
  driver's own (see `hci_usb.c`), but finished;
- a controller that calls reaches either the system or this host, never both; a
  DualSense that was heard here is handed over to the system;
- everything stands aside until the system has a new controller and has checked
  it;
- next to a DualSense of the system's, input is read in shares.

| Files | From | Commit |
|---|---|---|
| everything except `suspend.*` and `ns2.c` | [WhateverPad](https://github.com/andrescera/WhateverPad), a fork of [AnyPad PS5](https://codeberg.org/elmonomalva0/Any-Pad-ps5) by elmonomalvad0 (0.9.5-beta) | `dd0d12229a6bd4fef73a57bd47e8f569aab79e1c` |
| `suspend.*` | [ps5-wireless-pads](https://github.com/AngelLopezTorres/ps5-wireless-pads), a fork of PadBridge PS5 by X-F1REBALL-X | `33fa2fe4225f67748f688ee1016b5fab7cbb5605` |

AnyController's own code around them is `src/transport/bluetooth.c`. Keep fixes
there where possible, so these files can be updated from upstream.

Vibration of the Switch pads (`switch_level()` in profiles.c) follows
padbridge's mapswitch.c by sub0x00001 (GPL-3.0), whose table comes from SDL
(zlib licence). `ns2_rumble_block()` packs its bits as SDL does. The formats of
the 8BitDo and DualShock 3 reports were learnt from SDL, BlueZ and Linux's
hid-sony.

The tile in Media (`src/tile.c`) and the page that the PS5's browser keeps for it
(`panel/start.html`) work as OmniPad CE's by Spaced1127 and AnyPad PS5's by
elmonomalvad0 do (both GPL-3.0). The cats are drawn after the user's own.

Headphones (`a2dp.c`, `hfp.c`, `sbc.c`, `src/sound_source.c`, `src/sound_out.c`) are our own
code. How the console's sound is captured was learnt from
[FGG-PlayPods](https://github.com/FGGstore/FGG-PlayPods),
[BlueV](https://github.com/0xZ3n0x/BlueV) and
[HearBridge](https://github.com/X-F1REBALL-X/HearBridge-PS5) (GPL-3.0), what the
PS5's chip can take beside controllers from their users' reports, and report 0x17 of
the DualShock 4 from [DS4AudioStreamer](https://github.com/nefarius/DS4AudioStreamer) (MIT).

What a DualShock 4's speaker takes (32 kHz, dual channel, bitpool 25) was learnt from
SensePost's "Dual-Pod-Shock" and the ds4drv discussion on audio.

`src/trigger_fx.c` and `tools/trigger_fx_code.c`: what Astro Bot asks the triggers, and the
answers, are as [PoorDS4](https://github.com/ItsBlurf/PoorDS4) (GPL-3.0) and the [Astro Bot PC port](https://github.com/imnotsharingmyname/pcportastrobot) found them
out. `src/pad_sound_game.h` and `tools/pad_sound_code.c`: the layouts of sceAudioOut2 are as
[AnyPS5](https://github.com/boykopovar/AnyPS5) found them out.
