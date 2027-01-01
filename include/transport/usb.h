/*
 * USB transport — the PS5 exposes USB devices only through FreeBSD's ugen
 * driver (/dev/ugenB.A, /dev/usb/B.A.E). There is no uhid. Devices are
 * identified by VID/PID or, failing that, by the kind of interface they have
 * (XInput, Xbox One, HID gamepad), Sony's own HID driver is detached, and
 * reports are read and written on the endpoint nodes.
 */

#ifndef TRANSPORT_USB_H
#define TRANSPORT_USB_H

#include "../anycontroller.h"
#include "../controller.h"
#include "../../src/hub/kbm_wheel.h"
#include <stdint.h>

#define USB_MAX_DEVICES     MAX_CONTROLLERS
#define USB_MAX_ENDPOINT    15
#define USB_REPORT_DESC_MAX 2048     /* those of wheels with force feedback are long */

typedef struct {
    int       ctrl_fd;      /* /dev/usb/B.A.0 — held to keep the interface claimed */
    int       in_fd;        /* first interrupt IN endpoint — reports from the pad */
    int       side_fd;      /* the maker's own interface beside it, or -1 (vendor_pad.h) */
    int       side_out, side_iface;
    int       out_fd;       /* first OUT endpoint — commands to the pad, or -1 */
    uint16_t  vendor_id;
    uint16_t  product_id;
    char      name[16];     /* "B.A" */
    bool      active;
    KbmWheelId wheel;       /* mode 0: not a racing wheel */
    uint16_t  bcd;          /* its version, and what it calls itself: wheels only */
    char      product[40];
    bool      give_back;    /* when closed, the PS5 is to find it anew */
    int       report_desc_len;                  /* HID gamepads only */
    uint8_t   report_desc[USB_REPORT_DESC_MAX];
} UsbDevice;

/* Find one supported controller that isn't already open and fill in
 * ctrl->driver / fd / transport. Does not call driver->init.
 * Returns 0 if a controller was opened, -1 if none is available. */
int usb_open_next_controller(Controller *ctrl);

/* The open device behind ctrl->fd, or NULL. */
const UsbDevice *usb_device(int fd);

/* Read one raw report. Returns bytes read, 0 if none pending, -1 on
 * disconnect/error. Non-blocking. */
int usb_read_report(int fd, uint8_t *buf, int max_len);

/* Write one raw report to the OUT endpoint of the device whose IN endpoint
 * is fd (ctrl->fd). Returns bytes written, or -1 on error. */
int usb_write_report(int fd, const uint8_t *buf, int len);

/* Send output report `id` over the control pipe, as for devices without an OUT
 * endpoint. 0: sent. */
int usb_set_feature(int fd, int id, const uint8_t *buf, int len);

/* To the maker's own interface. */
int usb_write_side(int fd, const uint8_t *buf, int len);

/* Start-up commands to the bulk endpoint of a pad's second interface. */
int usb_vendor_commands(int fd, const uint8_t *const *cmd, const int *len, int n);

/* A request of the maker's own to the device, for wheels that change their mode.
 * Returns the bytes read or written, -1 on error. */
int usb_vendor_request(int fd, bool in, int request, int value, uint8_t *data, int len);

int usb_set_report(int fd, int id, const uint8_t *buf, int len);

/* Have the PS5 find the device again for itself once it is closed. */
void usb_give_back(int fd);

/* Look again at the devices nothing was found for: a setting changed. */
void usb_rescan(void);

/* ---- keyboards and mice, read in their boot protocol ---- */

#define USB_KBM_MAX 4

typedef struct {
    bool      active;
    char      name[16];
    uint16_t  vendor_id, product_id;
    int       ctrl_fd;
    int       kb_fd, mouse_fd;          /* -1: it has none */
    int       kb_iface, mouse_iface;
    int       taken_again;              /* how often the PS5 had it back */
    int       protocol_tries[2];        /* keyboard, mouse; -1: known to be right */
} UsbKbm;

/* Take one that is not held yet from the PS5. Its place 0..USB_KBM_MAX-1, or -1. */
int  usb_kbm_open(void);
UsbKbm *usb_kbm(int i);
/* The PS5's driver sometimes attaches again, or has changed the protocol: put
 * right, often at first and then now and then. False: it will not let go. */
bool usb_kbm_keep(int i);
void usb_kbm_close(int i, bool give_back);

/* Close a controller opened by usb_open_next_controller (by its fd). */
void usb_close_device(int fd);

int  usb_init(void);
void usb_shutdown(void);

#endif /* TRANSPORT_USB_H */
