/*
 * USB transport over FreeBSD ugen nodes (see usb.h).
 */

#include "../../include/transport/usb.h"
#include "../../include/transport/bluetooth.h"
#include "../../include/controller.h"
#include "../../include/controllers/usb_hid.h"
#include "../../include/controllers/vendor_pad.h"
#include "../../include/controllers/wheel.h"
#include "../../include/inputs.h"
#include "../hub/hid_boot.h"
#include "../bluetooth/log.h"
#include "../bluetooth/util.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <dev/usb/usb.h>
#include <dev/usb/usb_ioctl.h>
#include <ps5/klog.h>

#define REJECT_MAX  32
#define NAME_LEN    16

static UsbDevice usb_devices[USB_MAX_DEVICES];

/* Devices whose descriptor we read and that no driver supports. Rebuilt on
 * every scan from the nodes still present, so a reused address is retried.
 * Keeps the fast rescan from re-opening the PS5's internal USB devices. */
static char rejected[REJECT_MAX][NAME_LEN];
static int  rejected_count;

int usb_init(void)
{
    memset(usb_devices, 0, sizeof(usb_devices));
    rejected_count = 0;
    return 0;
}

static bool is_held(const char *name)
{
    for (int i = 0; i < USB_MAX_DEVICES; i++)
        if (usb_devices[i].active && strcmp(usb_devices[i].name, name) == 0)
            return true;
    return false;
}

static void reject(const char *name)
{
    if (rejected_count < REJECT_MAX)
        snprintf(rejected[rejected_count++], NAME_LEN, "%s", name);
}

/* ---- recognising controllers by their interface --------------------------- */

#define VID_SONY        0x054C
#define VID_NINTENDO    0x057E          /* theirs need a handshake: known ids only */
#define DESC_INTERFACE  0x04
#define DESC_ENDPOINT   0x05
#define DESC_HID        0x21
#define DESC_REPORT     0x22
#define SHORT_READ_OK   0x0004          /* USB_SHORT_XFER_OK, kernel-only in usbdi.h */

typedef struct {
    ControllerType type;            /* CTRL_TYPE_UNKNOWN: nothing for us */
    int iface_index, iface_number;
    int ep_in, ep_out;              /* interrupt endpoint numbers, 0: none */
    int report_desc_len;
} Match;

static ControllerType interface_type(const uint8_t *d)
{
    uint8_t cls = d[5], sub = d[6], proto = d[7];
    if (cls == 0xFF && sub == 0x5D && proto == 0x01) return CTRL_TYPE_XBOX_360;
    if (cls == 0xFF && sub == 0x47 && proto == 0xD0) return CTRL_TYPE_XBOX_ONE;
    if (cls == 0x03 && proto == 0) return CTRL_TYPE_GENERIC_HID;   /* not a boot keyboard or mouse */
    return CTRL_TYPE_UNKNOWN;
}

/* Next interface of a kind we know after number `after` (in descriptor order,
 * -1 for the first), with its interrupt endpoints. */
static bool match_interface(const uint8_t *cfg, int len, int after, Match *m)
{
    bool inside = false;
    int index = -1;

    memset(m, 0, sizeof(*m));
    for (int i = 0; i + 2 <= len && cfg[i] >= 2 && i + cfg[i] <= len; i += cfg[i]) {
        const uint8_t *d = &cfg[i];
        if (d[1] == DESC_INTERFACE && d[0] >= 9) {
            if (d[3] != 0) {            /* only alternate setting 0 */
                inside = false;
                continue;
            }
            index++;
            if (m->type != CTRL_TYPE_UNKNOWN && m->ep_in)
                break;                  /* complete */
            memset(m, 0, sizeof(*m));
            m->type = index > after ? interface_type(d) : CTRL_TYPE_UNKNOWN;
            m->iface_index = index;
            m->iface_number = d[2];
            inside = m->type != CTRL_TYPE_UNKNOWN;
        } else if (inside && d[1] == DESC_HID && d[0] >= 9 && d[6] == DESC_REPORT) {
            m->report_desc_len = d[7] | (d[8] << 8);
        } else if (inside && d[1] == DESC_ENDPOINT && d[0] >= 7 && (d[3] & 3) == 3) {
            if ((d[2] & 0x80) && !m->ep_in)
                m->ep_in = d[2] & 0x0F;
            else if (!(d[2] & 0x80) && !m->ep_out)
                m->ep_out = d[2] & 0x0F;
        }
    }
    return m->type != CTRL_TYPE_UNKNOWN && m->ep_in;
}

/* A HID gamepad the PS5 has no use for by itself; many dongles call theirs a
 * "Joystick". Left alone: anything else (keyboards, mice), and pads licensed for
 * PlayStation, which the PS5 already supports. Those answer its authentication
 * reports, 0xF0 to 0xF2, whatever their maker. */
static bool is_foreign_gamepad(const uint8_t *d, int len)
{
    uint32_t page = 0, usage = 0;
    bool gamepad = false, auth_f0 = false, auth_f1 = false;

    for (int i = 0; i < len; ) {
        int size = d[i] & 3, type = (d[i] >> 2) & 3, tag = d[i] >> 4;
        uint32_t v = 0;

        if (d[i] == 0xFE) {             /* long item */
            if (i + 1 >= len) break;
            i += 3 + d[i + 1];
            continue;
        }
        if (size == 3) size = 4;
        if (i + 1 + size > len) break;
        for (int k = 0; k < size; k++)
            v |= (uint32_t)d[i + 1 + k] << (8 * k);
        i += 1 + size;

        if (type == 1 && tag == 0x0) page = v;
        else if (type == 1 && tag == 0x8) { auth_f0 |= v == 0xF0; auth_f1 |= v == 0xF1; }
        else if (type == 2 && tag == 0x0) usage = size == 4 ? v : (page << 16) | v;
        else if (type == 0) {
            if (tag == 0xA && v == 1 && (usage == 0x00010005 || usage == 0x00010004)) gamepad = true;
            usage = 0;
        }
    }
    return gamepad && !(auth_f0 && auth_f1);
}

static int read_report_desc(int cfd, const Match *m, uint8_t *out)
{
    struct usb_ctl_request rq;
    int len = m->report_desc_len < USB_REPORT_DESC_MAX ? m->report_desc_len : USB_REPORT_DESC_MAX;

    if (len <= 0) return 0;
    memset(&rq, 0, sizeof(rq));
    rq.ucr_data = out;
    rq.ucr_flags = SHORT_READ_OK;
    rq.ucr_request.bmRequestType = UT_READ_INTERFACE;
    rq.ucr_request.bRequest = UR_GET_DESCRIPTOR;
    USETW2(rq.ucr_request.wValue, DESC_REPORT, 0);
    USETW(rq.ucr_request.wIndex, m->iface_number);
    USETW(rq.ucr_request.wLength, len);
    if (ioctl(cfd, USB_DO_REQUEST, &rq) != 0) return 0;
    return rq.ucr_actlen < len ? rq.ucr_actlen : len;
}

/* The driver for a device with no driver of its own. Only reads descriptors. */
static const ControllerDriver *match_driver(int cfd, uint16_t vid, uint16_t pid,
                                            Match *m, uint8_t *desc, int *desc_len)
{
    static uint8_t cfg[1024];
    struct usb_gen_descriptor gd;

    *desc_len = 0;
    memset(&gd, 0, sizeof(gd));
    gd.ugd_data = cfg;
    gd.ugd_maxlen = sizeof(cfg);
    gd.ugd_config_index = 0;
    if (ioctl(cfd, USB_GET_FULL_DESC, &gd) != 0)
        return NULL;
    int len = gd.ugd_actlen < sizeof(cfg) ? gd.ugd_actlen : (int)sizeof(cfg);

    /* Dongles often have a keyboard or mouse beside the gamepad. */
    bool ds4 = usb_hid_is_ds4(vid, pid);
    for (int after = -1; match_interface(cfg, len, after, m); after = m->iface_index) {
        if (m->type != CTRL_TYPE_GENERIC_HID)
            return controller_driver_find_by_type(m->type);
        if ((vid == VID_SONY && !ds4) || vid == VID_NINTENDO)
            continue;
        *desc_len = read_report_desc(cfd, m, desc);
        if (ds4 || is_foreign_gamepad(desc, *desc_len))
            return controller_driver_find_by_type(m->type);
    }
    *desc_len = 0;
    return NULL;
}

/* ---- racing wheels ------------------------------------------------------- */

#define WHEEL_TRIES 5          /* some change twice */

/* How often a wheel was told to change to its own mode and did not. */
static int wheel_tries;

static void product_name(int cfd, char out[40])
{
    struct usb_device_info di;

    memset(&di, 0, sizeof(di));
    if (ioctl(cfd, USB_GET_DEVICEINFO, &di) != 0) di.udi_product[0] = 0;
    di.udi_product[sizeof(di.udi_product) - 1] = 0;
    snprintf(out, 40, "%s", di.udi_product);
}

/* Whether it is a racing wheel, and where its reports come from. m: the interface
 * found for other drivers already, replaced by the wheel's. */
static bool find_wheel(int cfd, const struct usb_device_descriptor *dd, const char *product, KbmWheelId *id,
                       Match *m, uint8_t *desc, int *desc_len)
{
    static uint8_t cfg[1024];
    static WheelHid hid;
    uint16_t vid = UGETW(dd->idVendor), pid = UGETW(dd->idProduct), bcd = UGETW(dd->bcdDevice);
    bool xbox = m->type == CTRL_TYPE_XBOX_360;
    struct usb_gen_descriptor gd;
    KbmPadLayout l;
    Match at;

    memset(&gd, 0, sizeof(gd));
    gd.ugd_data = cfg;
    gd.ugd_maxlen = sizeof(cfg);
    if (ioctl(cfd, USB_GET_FULL_DESC, &gd) != 0) return false;
    int len = gd.ugd_actlen < sizeof(cfg) ? gd.ugd_actlen : (int)sizeof(cfg);

    if (wheel_identify(vid, pid, bcd, product, xbox, NULL, 0, id) && id->mode < WHEEL_HID) {     /* the hub's */
        if (id->mode == KBM_WHEEL_XINPUT) return xbox;
        if (!kbm_wheel_find_iface(cfg, (size_t)len, &l)) return false;
        memset(m, 0, sizeof(*m));
        m->type = CTRL_TYPE_GENERIC_HID;
        m->iface_index = m->iface_number = l.iface;
        m->ep_in = l.ep_in & 0x0F;
        m->ep_out = l.ep_out > 0 ? l.ep_out & 0x0F : 0;
        return true;
    }
    if (id->mode && m->type == CTRL_TYPE_XBOX_ONE)
        return wheel_changes(id->mode);         /* in Xbox mode, to be changed */

    /* The first interface that has something to steer with. */
    for (int after = -1; match_interface(cfg, len, after, &at); after = at.iface_index) {
        if (at.type != CTRL_TYPE_GENERIC_HID) continue;
        *desc_len = read_report_desc(cfd, &at, desc);
        if (!wheel_identify(vid, pid, bcd, product, xbox, desc, *desc_len, id)) continue;
        if (id->mode == WHEEL_HID && !wheel_hid_setup(&hid, vid, pid, product, desc, *desc_len)) continue;
        *m = at;
        return true;
    }
    return false;
}

static int open_endpoint(const char *name, int ep, int flags)
{
    char path[64];
    if (!ep) return -1;
    snprintf(path, sizeof(path), "/dev/usb/%s.%d", name, ep);
    return open(path, flags | O_NONBLOCK);
}

/* Opens the maker's own interface of a pad that is played through its Xbox one. */
static void open_side(UsbDevice *dev, int kind, int taken)
{
    static uint8_t cfg[1024];
    struct usb_gen_descriptor gd;
    Match m, best;
    int want = vendor_interface(kind), one = 1;

    memset(&gd, 0, sizeof(gd));
    memset(&best, 0, sizeof(best));
    gd.ugd_data = cfg;
    gd.ugd_maxlen = sizeof(cfg);
    if (ioctl(dev->ctrl_fd, USB_GET_FULL_DESC, &gd) != 0) return;
    int len = gd.ugd_actlen < sizeof(cfg) ? gd.ugd_actlen : (int)sizeof(cfg);

    for (int after = -1; match_interface(cfg, len, after, &m); after = m.iface_index) {
        if (m.type != CTRL_TYPE_GENERIC_HID || m.iface_index == taken) continue;
        if (!best.ep_in || m.iface_number == want) best = m;
    }
    if (!best.ep_in) return;
    int i = best.iface_index;
    ioctl(dev->ctrl_fd, USB_IFACE_DRIVER_DETACH, &i);
    i = best.iface_index;
    ioctl(dev->ctrl_fd, USB_CLAIM_INTERFACE, &i);
    dev->side_fd = open_endpoint(dev->name, best.ep_in, O_RDONLY);
    dev->side_out = open_endpoint(dev->name, best.ep_out, O_WRONLY);
    dev->side_iface = best.iface_number;
    if (dev->side_fd >= 0) ioctl(dev->side_fd, USB_SET_RX_SHORT_XFER, &one);
    log_line("usb %s: its own interface %d, IN ep%d OUT ep%d: %s", dev->name, best.iface_number, best.ep_in, best.ep_out,
             dev->side_fd >= 0 ? "open" : "not opened");
}

/* -------------------------------------------------------------------------- */

/* ---- a DualShock 3 ---------------------------------------------------------
 *
 * It learns over the cable which console it belongs to, and nothing else is done
 * with it here: feature report 0xF2 has its own address, 0xF5 the console's
 * (both highest byte first), as in Linux's hid-sony and BlueZ's sixaxis. */

#define PID_DS3         0x0268
#define DS3_TRIES       4

static bool feature_report(int cfd, int id, bool set, uint8_t *data, int len)
{
    struct usb_ctl_request rq;

    memset(&rq, 0, sizeof(rq));
    rq.ucr_data = data;
    rq.ucr_flags = set ? 0 : SHORT_READ_OK;
    rq.ucr_request.bmRequestType = set ? UT_WRITE_CLASS_INTERFACE : UT_READ_CLASS_INTERFACE;
    rq.ucr_request.bRequest = set ? 0x09 : 0x01;        /* SET_REPORT, GET_REPORT */
    USETW2(rq.ucr_request.wValue, 0x03, id);
    USETW(rq.ucr_request.wIndex, 0);
    USETW(rq.ucr_request.wLength, len);
    return ioctl(cfd, USB_DO_REQUEST, &rq) == 0;
}

/* Clones that take their reports the way the real one does not say so here. */
static bool ds3_is_clone(int cfd)
{
    struct usb_device_info di;

    memset(&di, 0, sizeof(di));
    if (ioctl(cfd, USB_GET_DEVICEINFO, &di) != 0) return false;
    di.udi_product[sizeof(di.udi_product) - 1] = di.udi_vendor[sizeof(di.udi_vendor) - 1] = 0;
    return strcasestr(di.udi_product, "shanwan") || strcasestr(di.udi_vendor, "shanwan");
}

/* False: not now, to be tried again. */
static bool ds3_introduce(int cfd)
{
    static int failed;
    static long next_ms;
    long now = now_ms();
    uint8_t f2[17] = { 0 }, f5[8] = { 0x01, 0x00 }, back[8] = { 0 }, pad[6], ours[6];

    if (now < next_ms) return false;
    next_ms = now + 1000;
    if (!bt_address(ours)) return false;                /* Bluetooth is not up yet */
    for (int i = 0; i < 6; i++) f5[2 + i] = ours[5 - i];
    static const uint8_t none[6];
    if (feature_report(cfd, 0xF2, false, f2, sizeof(f2)) && memcmp(f2 + 4, none, 6) != 0 &&
        feature_report(cfd, 0xF5, true, f5, sizeof(f5))) {
        bool kept = feature_report(cfd, 0xF5, false, back, sizeof(back)) && memcmp(back + 2, f5 + 2, 6) == 0;
        /* Some clones take it but do not say so when asked: believed the last time. */
        if (kept || failed == DS3_TRIES - 1) {
            for (int i = 0; i < 6; i++) pad[i] = f2[9 - i];
            failed = 0;
            bt_ds3_introduced(pad, ds3_is_clone(cfd));
            return true;
        }
    }
    klog_printf("[AnyController] DualShock 3: address not taken, errno=%d\n", errno);
    if (++failed < DS3_TRIES) return false;
    failed = 0;
    bt_ds3_introduced(NULL, false);
    return true;
}

static int try_open(const char *name, Controller *ctrl)
{
    char path[64];
    snprintf(path, sizeof(path), "/dev/usb/%s.0", name);

    int cfd = open(path, O_RDWR);
    if (cfd < 0) return -1;

    struct usb_device_descriptor dd;
    memset(&dd, 0, sizeof(dd));
    if (ioctl(cfd, USB_GET_DEVICE_DESC, &dd) != 0) {
        close(cfd);
        return -1;
    }
    uint16_t vid = UGETW(dd.idVendor);
    uint16_t pid = UGETW(dd.idProduct);

    /* It learns the console's address first, then plays on its cable. */
    if (vid == VID_SONY && pid == PID_DS3 && !ds3_introduce(cfd)) {
        close(cfd);
        return -1;
    }

    static uint8_t desc[USB_REPORT_DESC_MAX];
    int desc_len = 0;
    Match m;
    memset(&m, 0, sizeof(m));

    const ControllerDriver *drv = controller_driver_find(vid, pid);
    bool by_interface = !drv;
    if (by_interface)
        drv = match_driver(cfd, vid, pid, &m, desc, &desc_len);
    KbmWheelId wheel;
    char product[40] = "";
    memset(&wheel, 0, sizeof(wheel));
    if (by_interface && inputs_wheel_on()) {
        static uint8_t wheel_desc[USB_REPORT_DESC_MAX];
        Match at = m;
        int n = 0;
        product_name(cfd, product);
        if (find_wheel(cfd, &dd, product, &wheel, &at, wheel_desc, &n)) {
            bool changes = wheel_changes(wheel.mode);
            if (!changes)
                wheel_tries = 0;
            if (!changes || wheel_tries < WHEEL_TRIES) {
                drv = wheel_get_driver();
                wheel_tries += changes;
                m = at;
                memcpy(desc, wheel_desc, sizeof(desc));
                desc_len = n;
            }
        }
        if (drv != wheel_get_driver())
            memset(&wheel, 0, sizeof(wheel));
    }
    if (!drv) {
        log_line("usb %s: %04x:%04x is not a controller for us", name, vid, pid);
        reject(name);
        close(cfd);
        return -1;
    }

    UsbDevice *slot = NULL;
    for (int i = 0; i < USB_MAX_DEVICES; i++)
        if (!usb_devices[i].active) { slot = &usb_devices[i]; break; }
    if (!slot) {
        close(cfd);
        return -1;
    }

    if (m.type == CTRL_TYPE_XBOX_ONE) {
        /* The PS5 enumerates these but never configures them. */
        int config = 0;
        if (ioctl(cfd, USB_SET_CONFIG, &config) != 0)
            klog_printf("[AnyController] usb %s: set config errno=%d\n", name, errno);
    }

    int iface = m.iface_index;
    ioctl(cfd, USB_IFACE_DRIVER_DETACH, &iface);
    iface = m.iface_index;
    if (ioctl(cfd, USB_CLAIM_INTERFACE, &iface) != 0)
        klog_printf("[AnyController] usb %s: claim interface errno=%d\n", name, errno);

    /* ugen exposes each direction of an endpoint separately and refuses an
     * open in a direction the endpoint lacks (EPERM), so probe for the first
     * IN and first OUT endpoint instead of assuming one bidirectional ep. */
    int in_fd = -1, out_fd = -1, in_ep = 0, out_ep = 0;
    if (by_interface) {
        in_ep = m.ep_in;
        out_ep = m.ep_out;
        in_fd = open_endpoint(name, in_ep, O_RDONLY);
        out_fd = open_endpoint(name, out_ep, O_WRONLY);
    }
    for (int ep = 1; ep <= USB_MAX_ENDPOINT && in_fd < 0 && !by_interface; ep++) {
        snprintf(path, sizeof(path), "/dev/usb/%s.%d", name, ep);
        in_fd = open(path, O_RDONLY | O_NONBLOCK);
        in_ep = ep;
    }
    for (int ep = 1; ep <= USB_MAX_ENDPOINT && out_fd < 0 && !by_interface; ep++) {
        snprintf(path, sizeof(path), "/dev/usb/%s.%d", name, ep);
        out_fd = open(path, O_WRONLY | O_NONBLOCK);
        out_ep = ep;
    }
    if (in_fd < 0) {
        klog_printf("[AnyController] usb %s: no readable endpoint, skipping device\n", name);
        if (out_fd >= 0) close(out_fd);
        close(cfd);
        reject(name);
        return -1;
    }
    int one = 1;
    ioctl(in_fd, USB_SET_RX_SHORT_XFER, &one);
    klog_printf("[AnyController] usb %s: IN ep%d, OUT %s%d\n", name, in_ep,
                out_fd >= 0 ? "ep" : "none ", out_fd >= 0 ? out_ep : 0);

    slot->ctrl_fd    = cfd;
    slot->in_fd      = in_fd;
    slot->out_fd     = out_fd;
    slot->side_fd    = slot->side_out = -1;
    slot->vendor_id  = vid;
    slot->product_id = pid;
    slot->report_desc_len = desc_len;
    slot->wheel      = wheel;
    slot->bcd        = UGETW(dd.bcdDevice);
    snprintf(slot->product, sizeof(slot->product), "%s", product);
    slot->give_back  = false;
    memcpy(slot->report_desc, desc, sizeof(desc));
    snprintf(slot->name, NAME_LEN, "%s", name);
    slot->active     = true;
    if (m.type == CTRL_TYPE_XBOX_360 && vendor_kind(vid, pid))
        open_side(slot, vendor_kind(vid, pid), m.iface_index);

    ctrl->driver    = drv;
    ctrl->fd        = in_fd;
    ctrl->state     = CTRL_STATE_CONNECTING;

    klog_printf("[AnyController] usb %s: opened %s (%04x:%04x)\n",
                name, drv->name, vid, pid);
    return 0;
}

int usb_open_next_controller(Controller *ctrl)
{
    DIR *d = opendir("/dev");
    if (!d) return -1;

    char prev[REJECT_MAX][NAME_LEN];
    int  prev_count = rejected_count;
    memcpy(prev, rejected, sizeof(prev));
    rejected_count = 0;

    int result = -1;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (strncmp(e->d_name, "ugen", 4) != 0) continue;
        const char *name = e->d_name + 4;

        bool was_rejected = false;
        for (int i = 0; i < prev_count && !was_rejected; i++)
            was_rejected = strcmp(prev[i], name) == 0;
        if (was_rejected) {
            reject(name);
            continue;
        }
        if (result == 0 || is_held(name)) continue;
        if (try_open(name, ctrl) == 0) result = 0;
    }
    closedir(d);
    return result;
}

static UsbDevice *find_by_in_fd(int fd);

int usb_read_report(int fd, uint8_t *buf, int max_len)
{
    int n = read(fd, buf, max_len);
    if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
        return -1;
    if (n > 0)
        return n;
    UsbDevice *dev = find_by_in_fd(fd);
    if (dev && dev->side_fd >= 0 && (n = read(dev->side_fd, buf, max_len)) > 0)
        return n;
    return 0;
}

static UsbDevice *find_by_in_fd(int fd)
{
    for (int i = 0; i < USB_MAX_DEVICES; i++)
        if (usb_devices[i].active && usb_devices[i].in_fd == fd)
            return &usb_devices[i];
    return NULL;
}

const UsbDevice *usb_device(int fd)
{
    return find_by_in_fd(fd);
}

int usb_write_report(int fd, const uint8_t *buf, int len)
{
    UsbDevice *dev = find_by_in_fd(fd);
    if (!dev || dev->out_fd < 0) return -1;
    int n = write(dev->out_fd, buf, len);
    if (n < 0) return -1;
    return n;
}

int usb_write_side(int fd, const uint8_t *buf, int len)
{
    UsbDevice *dev = find_by_in_fd(fd);
    struct usb_ctl_request rq;
    uint8_t data[64];

    if (!dev || dev->side_fd < 0 || len > (int)sizeof(data)) return -1;
    if (dev->side_out >= 0 && write(dev->side_out, buf, len) == len) return len;
    memcpy(data, buf, len);
    memset(&rq, 0, sizeof(rq));
    rq.ucr_data = data;
    rq.ucr_request.bmRequestType = UT_WRITE_CLASS_INTERFACE;
    rq.ucr_request.bRequest = 0x09;
    USETW2(rq.ucr_request.wValue, 0x02, buf[0]);
    USETW(rq.ucr_request.wIndex, dev->side_iface);
    USETW(rq.ucr_request.wLength, len);
    return ioctl(dev->ctrl_fd, USB_DO_REQUEST, &rq) == 0 ? len : -1;
}

int usb_vendor_request(int fd, bool in, int request, int value, uint8_t *data, int len)
{
    UsbDevice *dev = find_by_in_fd(fd);
    struct usb_ctl_request rq;

    if (!dev) return -1;
    memset(&rq, 0, sizeof(rq));
    rq.ucr_data = data;
    rq.ucr_flags = in ? SHORT_READ_OK : 0;
    rq.ucr_request.bmRequestType = in ? UT_READ_VENDOR_INTERFACE : UT_WRITE_VENDOR_INTERFACE;
    rq.ucr_request.bRequest = (uint8_t)request;
    USETW(rq.ucr_request.wValue, value);
    USETW(rq.ucr_request.wIndex, 0);
    USETW(rq.ucr_request.wLength, len);
    if (ioctl(dev->ctrl_fd, USB_DO_REQUEST, &rq) != 0) return -1;
    return in ? rq.ucr_actlen : len;
}

int usb_set_report(int fd, int id, const uint8_t *buf, int len)
{
    UsbDevice *dev = find_by_in_fd(fd);
    struct usb_ctl_request rq;
    uint8_t data[64];

    if (!dev || len > (int)sizeof(data)) return -1;
    memcpy(data, buf, len);
    memset(&rq, 0, sizeof(rq));
    rq.ucr_data = data;
    rq.ucr_request.bmRequestType = UT_WRITE_CLASS_INTERFACE;
    rq.ucr_request.bRequest = 0x09;                 /* SET_REPORT */
    USETW2(rq.ucr_request.wValue, 0x02, id);        /* an output report */
    USETW(rq.ucr_request.wIndex, 0);
    USETW(rq.ucr_request.wLength, len);
    return ioctl(dev->ctrl_fd, USB_DO_REQUEST, &rq) == 0 ? 0 : -1;
}

int usb_set_feature(int fd, int id, const uint8_t *buf, int len)
{
    UsbDevice *dev = find_by_in_fd(fd);
    uint8_t data[64];

    if (!dev || len > (int)sizeof(data)) return -1;
    memcpy(data, buf, len);
    return feature_report(dev->ctrl_fd, id, true, data, len) ? 0 : -1;
}

/* The bulk endpoints of a device's own (class 0xFF) interface. */
static bool vendor_endpoints(int cfd, int *iface, int *in, int *out)
{
    static uint8_t cfg[1024];
    struct usb_gen_descriptor gd;
    int index = -1;
    bool inside = false;

    memset(&gd, 0, sizeof(gd));
    gd.ugd_data = cfg;
    gd.ugd_maxlen = sizeof(cfg);
    if (ioctl(cfd, USB_GET_FULL_DESC, &gd) != 0) return false;
    int len = gd.ugd_actlen < sizeof(cfg) ? gd.ugd_actlen : (int)sizeof(cfg);

    *in = *out = 0;
    for (int i = 0; i + 2 <= len && cfg[i] >= 2 && i + cfg[i] <= len; i += cfg[i]) {
        const uint8_t *d = &cfg[i];
        if (d[1] == DESC_INTERFACE && d[0] >= 9) {
            if (d[3] != 0) { inside = false; continue; }
            index++;
            if (*out) break;
            inside = d[5] == 0xFF;
            if (inside) *iface = index;
        } else if (inside && d[1] == DESC_ENDPOINT && d[0] >= 7 && (d[3] & 3) == 2) {
            if (d[2] & 0x80) *in = d[2] & 0x0F;
            else             *out = d[2] & 0x0F;
        }
    }
    return *out != 0;
}

int usb_vendor_commands(int fd, const uint8_t *const *cmd, const int *len, int n)
{
    UsbDevice *dev = find_by_in_fd(fd);
    int iface = 0, ep_in = 0, ep_out = 0, sent = 0;
    uint8_t reply[64];

    if (!dev || !vendor_endpoints(dev->ctrl_fd, &iface, &ep_in, &ep_out)) return -1;
    int i = iface;
    ioctl(dev->ctrl_fd, USB_IFACE_DRIVER_DETACH, &i);
    i = iface;
    ioctl(dev->ctrl_fd, USB_CLAIM_INTERFACE, &i);

    int out = open_endpoint(dev->name, ep_out, O_WRONLY);
    int in = open_endpoint(dev->name, ep_in, O_RDONLY);
    if (out >= 0) {
        int one = 1;
        if (in >= 0) ioctl(in, USB_SET_RX_SHORT_XFER, &one);
        for (; sent < n; sent++) {
            if (write(out, cmd[sent], len[sent]) != len[sent]) break;
            /* each is answered before the next is taken */
            for (int w = 0; in >= 0 && w < 100 && read(in, reply, sizeof(reply)) <= 0; w++)
                usleep(1000);
        }
        close(out);
    }
    if (in >= 0) close(in);
    return sent == n ? 0 : -1;
}

/* As if it was unplugged and plugged in: the PS5's own driver takes it. */
static void hand_over(int cfd, const char *name)
{
    int none = 0;
    int rc = ioctl(cfd, USB_DEVICEENUMERATE, &none);
    klog_printf("[AnyController] usb %s: given back to the PS5, rc=%d\n", name, rc);
}

void usb_give_back(int fd)
{
    UsbDevice *dev = find_by_in_fd(fd);
    if (dev) dev->give_back = true;
}

static void close_device(UsbDevice *dev)
{
    close(dev->in_fd);
    if (dev->out_fd >= 0) close(dev->out_fd);
    if (dev->side_fd >= 0) close(dev->side_fd);
    if (dev->side_out >= 0) close(dev->side_out);
    if (dev->give_back) hand_over(dev->ctrl_fd, dev->name);
    close(dev->ctrl_fd);
    dev->active = false;
}

void usb_close_device(int fd)
{
    UsbDevice *dev = find_by_in_fd(fd);
    if (dev) close_device(dev);
}

void usb_shutdown(void)
{
    for (int i = 0; i < USB_MAX_DEVICES; i++)
        if (usb_devices[i].active)
            close_device(&usb_devices[i]);
}

/* ---- keyboards and mice --------------------------------------------------- */

static UsbKbm kbms[USB_KBM_MAX];
static char   not_kbm[REJECT_MAX][NAME_LEN];    /* as `rejected`, for these */
static int    not_kbm_count;

void usb_rescan(void)
{
    rejected_count = 0;
    not_kbm_count = 0;
    wheel_tries = 0;
}

UsbKbm *usb_kbm(int i)
{
    return i >= 0 && i < USB_KBM_MAX && kbms[i].active ? &kbms[i] : NULL;
}

/* SET_PROTOCOL: reports as the BIOS reads them, the same from every maker. */
static bool boot_protocol(int cfd, int iface)
{
    struct usb_ctl_request rq;

    memset(&rq, 0, sizeof(rq));
    rq.ucr_request.bmRequestType = UT_WRITE_CLASS_INTERFACE;
    rq.ucr_request.bRequest = 0x0B;
    USETW(rq.ucr_request.wValue, 0);
    USETW(rq.ucr_request.wIndex, iface);
    USETW(rq.ucr_request.wLength, 0);
    return ioctl(cfd, USB_DO_REQUEST, &rq) == 0;
}

static void take_interface(int cfd, int iface)
{
    int i = iface;

    ioctl(cfd, USB_IFACE_DRIVER_DETACH, &i);
    i = iface;
    ioctl(cfd, USB_CLAIM_INTERFACE, &i);
    if (!boot_protocol(cfd, iface))
        klog_printf("[AnyController] usb: boot protocol refused, errno=%d\n", errno);
}

/* 1: opened in slot k. 0: not now. -1: not a keyboard or mouse, or not for us. */
static int try_kbm(const char *name, int k)
{
    static uint8_t cfg[1024], desc[USB_REPORT_DESC_MAX];
    struct usb_device_descriptor dd;
    struct usb_gen_descriptor gd;
    HidBootLayout l;
    KbmWheelId wheel;
    Match m;
    char path[64];
    int desc_len = 0;

    snprintf(path, sizeof(path), "/dev/usb/%s.0", name);
    int cfd = open(path, O_RDWR);
    if (cfd < 0) return 0;
    memset(&dd, 0, sizeof(dd));
    memset(&gd, 0, sizeof(gd));
    memset(&m, 0, sizeof(m));
    gd.ugd_data = cfg;
    gd.ugd_maxlen = sizeof(cfg);
    if (ioctl(cfd, USB_GET_DEVICE_DESC, &dd) != 0 || ioctl(cfd, USB_GET_FULL_DESC, &gd) != 0) {
        close(cfd);
        return 0;
    }
    uint16_t vid = UGETW(dd.idVendor), pid = UGETW(dd.idProduct);
    int len = gd.ugd_actlen < sizeof(cfg) ? gd.ugd_actlen : (int)sizeof(cfg);
    /* A gamepad's receiver may have a keyboard beside it: that stays a gamepad. */
    if (vid == VID_SONY || !hid_boot_find(cfg, (size_t)len, &l) || controller_driver_find(vid, pid) ||
        match_driver(cfd, vid, pid, &m, desc, &desc_len) ||
        wheel_identify(vid, pid, UGETW(dd.bcdDevice), "", false, NULL, 0, &wheel)) {
        close(cfd);
        return -1;
    }

    UsbKbm *u = &kbms[k];
    memset(u, 0, sizeof(*u));
    u->ctrl_fd = cfd;
    u->kb_fd = u->mouse_fd = -1;
    u->kb_iface = l.keyboard_iface;
    u->mouse_iface = l.mouse_iface;
    u->vendor_id = vid;
    u->product_id = pid;
    snprintf(u->name, sizeof(u->name), "%s", name);
    int one = 1;
    if (l.keyboard_ep >= 0) {
        take_interface(cfd, l.keyboard_iface);
        u->kb_fd = open_endpoint(name, l.keyboard_ep & 0x0F, O_RDONLY);
        if (u->kb_fd >= 0) ioctl(u->kb_fd, USB_SET_RX_SHORT_XFER, &one);
    }
    if (l.mouse_ep >= 0) {
        take_interface(cfd, l.mouse_iface);
        u->mouse_fd = open_endpoint(name, l.mouse_ep & 0x0F, O_RDONLY);
        if (u->mouse_fd >= 0) ioctl(u->mouse_fd, USB_SET_RX_SHORT_XFER, &one);
    }
    if (u->kb_fd < 0 && u->mouse_fd < 0) {
        klog_printf("[AnyController] usb %s: keyboard/mouse not readable, errno=%d\n", name, errno);
        hand_over(cfd, name);
        close(cfd);
        return -1;
    }
    u->active = true;
    klog_printf("[AnyController] usb %s: %04x:%04x keyboard ep%d mouse ep%d\n", name, vid, pid,
                l.keyboard_ep, l.mouse_ep);
    return 1;
}

int usb_kbm_open(void)
{
    char prev[REJECT_MAX][NAME_LEN];
    int prev_count = not_kbm_count, k = 0, got = -1;
    struct dirent *e;
    DIR *d;

    while (k < USB_KBM_MAX && kbms[k].active) k++;
    if (k == USB_KBM_MAX || !(d = opendir("/dev"))) return -1;
    memcpy(prev, not_kbm, sizeof(prev));
    not_kbm_count = 0;
    while ((e = readdir(d))) {
        if (strncmp(e->d_name, "ugen", 4) != 0) continue;
        const char *name = e->d_name + 4;
        bool skip = is_held(name), no = false;
        for (int i = 0; i < USB_KBM_MAX; i++)
            skip |= kbms[i].active && strcmp(kbms[i].name, name) == 0;
        for (int i = 0; i < prev_count; i++)
            no |= strcmp(prev[i], name) == 0;
        if (skip) continue;
        if (!no && got < 0) {
            int r = try_kbm(name, k);
            if (r > 0) got = k;
            no = r < 0;
        }
        if (no && not_kbm_count < REJECT_MAX)
            snprintf(not_kbm[not_kbm_count++], NAME_LEN, "%s", name);
    }
    closedir(d);
    return got;
}

/* GET_PROTOCOL: 0 boot, 1 report, -1 it does not say. */
static int protocol(int cfd, int iface)
{
    struct usb_ctl_request rq;
    uint8_t v = 0xFF;

    memset(&rq, 0, sizeof(rq));
    rq.ucr_data = &v;
    rq.ucr_request.bmRequestType = UT_READ_CLASS_INTERFACE;
    rq.ucr_request.bRequest = 0x03;
    USETW(rq.ucr_request.wValue, 0);
    USETW(rq.ucr_request.wIndex, iface);
    USETW(rq.ucr_request.wLength, 1);
    if (ioctl(cfd, USB_DO_REQUEST, &rq) != 0) return -1;
    return v;
}

#define TAKE_AGAIN_MAX 20
#define PROTOCOL_TRIES 5

bool usb_kbm_keep(int i)
{
    UsbKbm *u = usb_kbm(i);

    for (int k = 0; u && k < 2; k++) {
        int iface = k ? u->mouse_iface : u->kb_iface, q = iface;
        if (iface < 0) continue;
        if (ioctl(u->ctrl_fd, USB_IFACE_DRIVER_ACTIVE, &q) == 0) {
            if (u->taken_again >= TAKE_AGAIN_MAX) return false;
            u->taken_again++;
            klog_printf("[AnyController] usb %s: the PS5 had interface %d back\n", u->name, iface);
            take_interface(u->ctrl_fd, iface);
            u->protocol_tries[k] = 0;
        }
        if (u->protocol_tries[k] < 0 || u->protocol_tries[k] >= PROTOCOL_TRIES) continue;
        if (protocol(u->ctrl_fd, iface) == 1) {
            u->protocol_tries[k]++;
            boot_protocol(u->ctrl_fd, iface);
        } else {
            u->protocol_tries[k] = -1;
        }
    }
    return true;
}

void usb_kbm_close(int i, bool give_back)
{
    UsbKbm *u = usb_kbm(i);

    if (!u) return;
    if (u->kb_fd >= 0) close(u->kb_fd);
    if (u->mouse_fd >= 0) close(u->mouse_fd);
    if (give_back) hand_over(u->ctrl_fd, u->name);
    close(u->ctrl_fd);
    u->active = false;
}
