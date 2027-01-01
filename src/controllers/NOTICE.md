# Racing wheels

`wheel_hid.c` was written for this program. No code was copied; the ids, the places of
the controls in the reports, the button numbers and the commands were taken from:

- Linux: `hid-lg4ff.c`, `hid-lg.c`, `hid-thrustmaster.c`, `xpad.c` (GPL-2.0)
- [berarma/new-lg4ff](https://github.com/berarma/new-lg4ff) (GPL-2.0) and
  [berarma/oversteer](https://github.com/berarma/oversteer) (GPL-3.0): which axis is which pedal
- [Kimplul/hid-tmff2](https://github.com/Kimplul/hid-tmff2) (GPL-2.0-or-later): Thrustmaster T300 RS, T248, TX, TS-PC, TS-XW
- [scarburato/t150_driver](https://github.com/scarburato/t150_driver) (GPL-2.0) and
  [her001/tmdrv](https://github.com/her001/tmdrv) (GPL-3.0): T150, TMX, and how they are started
- [gotzl/hid-fanatecff](https://github.com/gotzl/hid-fanatecff) (GPL-2.0): Fanatec's buttons
- [JacKeTUs/linux-steering-wheels](https://github.com/JacKeTUs/linux-steering-wheels) and
  [universal-pidff](https://github.com/JacKeTUs/universal-pidff): ids of Moza, Simagic, Cammus, Asetek, PXN and others
- [sonik-br/lgff_wheel_adapter](https://github.com/sonik-br/lgff_wheel_adapter): the reports of older Logitech wheels
- [SDL](https://github.com/libsdl-org/SDL) (zlib): ids

None of these wheels was at hand. What is not known for sure is marked in the code.

The jack of Xbox controllers (`gip_sound.c`) follows [xone](https://github.com/dlundqvist/xone)
(GPL-2.0-or-later), a fork of [medusalix/xone](https://github.com/medusalix/xone).
