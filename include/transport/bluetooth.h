/*
 * Bluetooth transport — pads paired through the console's own Bluetooth chip.
 *
 * The chip (/dev/ugen0.2) stays with Sony's driver: the HCI endpoints are read
 * alongside it, nothing is detached. The Bluetooth host itself lives in
 * src/bluetooth/ (see the NOTICE there); this layer owns its lifetime, looks
 * for controllers in pairing mode, and turns them into virtual DualSenses
 * through vpad.c.
 */

#ifndef TRANSPORT_BLUETOOTH_H
#define TRANSPORT_BLUETOOTH_H

#include "../controller.h"
#include <stdbool.h>

typedef struct {
    /* On-screen notification, printf style. */
    void (*notify)(const char *fmt, ...);
    /* Called whenever the Bluetooth host waits for the chip, so USB pads keep
     * being served. Must not call back into this layer. */
    void (*idle)(void);
} BtHooks;

/* Prepare state. The chip is opened by the first bt_poll. */
/* A pad on the cable, `u` 0..BT_USB_PADS-1: its virtual pad (handle < 0: gone),
 * what it is and what it holds now. The motors for it are worked out along with
 * the wireless ones, and the panel shows it. */
#define BT_USB_PADS 4
void bt_usb_pad(int u, int32_t handle, const char *name, uint16_t vid, uint16_t pid,
                bool rumbles, const NormalizedInput *in);
/* The button choice made on the panel, for the pad in place unit. */
/* Its extra buttons that were taught on the panel: every report as it came, then the
 * state read from it. */
void bt_usb_raw(int unit, uint16_t vid, uint16_t pid, const uint8_t *r, int len);
void bt_usb_taught(int unit, uint16_t vid, uint16_t pid, NormalizedInput *in);
void bt_usb_remap(int unit, uint16_t vid, uint16_t pid, NormalizedInput *in);
void bt_usb_motors(int u, uint8_t *large, uint8_t *small);
/* Whose virtual pad that is, for the person: wireless ones and those on the cable. */
const char *bt_pad_name(int32_t handle);

void bt_init(const BtHooks *hooks);

/* Run Bluetooth for about wait_ms. Returns false if it is closed, in which
 * case it returned at once and the caller should sleep instead. */
bool bt_poll(int wait_ms);

/* The console's Bluetooth address, lowest byte first. False while the chip is not
 * open. Both of these may be called from `idle`. */
bool bt_address(unsigned char out[6]);
/* A DualShock 3 on a cable (its address lowest byte first) was told that address,
 * NULL: it did not take it. */
void bt_ds3_introduced(const unsigned char addr[6], bool clone);

/* The console is going to rest mode: switch the pads off and let go of the
 * chip. bt_wake opens it again; pads paired before reconnect. */
void bt_sleep(void);
void bt_wake(void);

/* Switch the pads off, put the chip's settings back and let go of it, before
 * stop_limit (util.h) if that is set. */
void bt_shutdown(void);

/* For a signal handler, when bt_shutdown() is not to come any more: gives the
 * system back what it cannot do without. */
void bt_emergency(void);

#endif /* TRANSPORT_BLUETOOTH_H */
