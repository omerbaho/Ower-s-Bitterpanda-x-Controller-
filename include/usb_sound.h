/*
 * Sound to a USB device: headphones, or the jack of a pad on its cable. Speaks the USB
 * audio class (1 and 2), and Xbox pads' own packets. In 8 ms pieces, six on their way.
 */
#ifndef USB_SOUND_H
#define USB_SOUND_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int rate, bytes;                    /* of one sample; always two channels */
    int iface_index, iface, alt, ep;
    int max;                            /* bytes in one packet */
    int per_ms;                         /* packets */
    int set_rate;                       /* 1: told to the endpoint, 2: to a clock */
    int clock, control_iface;
} UsbSoundFormat;

/* The best way to send it two channels, out of its configuration. */
bool usb_sound_find(const uint8_t *cfg, int len, bool high_speed, UsbSoundFormat *f);
/* An Xbox pad's interface for sound. */
bool usb_sound_find_gip(const uint8_t *cfg, int len, UsbSoundFormat *f);

typedef struct UsbSound UsbSound;
/* name: "B.A". client: 0, or an Xbox pad's headset and then `rate` is what it agreed to. */
#define USB_SOUND_SPEAKER (-2)          /* as client: a pad's own speaker */
UsbSound *usb_sound_open(const char *name, int client, int rate);
bool usb_sound_tick(UsbSound *u, long now);     /* false: it is gone */
void usb_sound_close(UsbSound *u, bool give_back);

/* Only opens an Xbox pad's interface for sound: its headset waits for that. */
void usb_sound_way(const char *name);

/* A USB device that is headphones and nothing else we use: its name in "B.A", what it
 * calls itself. `skip` says which are in use. */
bool usb_sound_headset(char name[16], char product[40], bool (*skip)(const char *name));

#endif
