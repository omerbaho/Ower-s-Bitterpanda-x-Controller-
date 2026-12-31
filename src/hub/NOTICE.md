# Keyboard, mouse and racing wheels

These files are copied unchanged from
[PS5 Control Hub](https://github.com/coru182/PS5-Control-Hub) by coru182,
commit `7d7681b`, under GPL-3.0-or-later: the keyboard/mouse engine, the key
names, the boot-protocol finder, the fixes for mice and keyboards that do not
send boot reports, and the wheel reports and commands.

Its wheel code credits Linux's hid-lg4ff and new-lg4ff, hid-tmff2, GIMX, lib-g29
and ikt32's GTAVManualTransmission: see `kbm_wheel.h`.

Also from there, unchanged: the keys of about 50 games, the templates and the
list of titles (`kbm_builtin_gen.*`, made from `profiles/`; the labels were
translated into Turkish here), the profile code (`kbm_config.*`). GTA VI's 1:1
mouse and vehicle detection (`kbm_gta6_rawaim.*`) is soldsawn's, from
[ps5-gta6-rawaim](https://github.com/soldsawn/ps5-gta6-rawaim) commit `d115edd`,
GPL-3.0-or-later; its addresses for 01.003.001 are by yota79. What was changed
there is said at its top. `kbm_ws.c` is Control Hub's
`kbm_netin.c` without the server. The titles are from
[PlayStation-Titles](https://github.com/andshrew/PlayStation-Titles) by andshrew,
MIT, see `profiles/data/titledb/`. `own_libc.h` is this project's.

`src/netinput.c`, `src/game_watch.c`, `panel/play.html`,
`src/inputs.c`, `src/controllers/wheel.c` and the parts of `src/transport/usb.c`
and `src/main.c` that use them are this project's own. They read the endpoints
the way the rest of this program does, follow Control Hub's steps for taking a
device from the PS5 (detach, boot protocol, take it back if the system attaches
again) and giving it back (USB_DEVICEENUMERATE), and start from its defaults. F6,
F8 and Create + Options on a wheel do what they do in Control Hub.
