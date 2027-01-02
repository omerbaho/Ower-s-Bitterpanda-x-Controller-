/*
 * Sound to USB devices (see usb_sound.h).
 */
#include "../include/usb_sound.h"
#include "../include/sound_out.h"
#include "bluetooth/log.h"
#include "bluetooth/util.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <dev/usb/usb.h>
#include <dev/usb/usb_ioctl.h>

#define PIECE_MS    8
#define PIECES      6                   /* the main loop may be away for 40 ms */
#define PACKETS     (PIECE_MS * 8)      /* at most: one every 125 us */
#define PACKET_MAX  1024
#define CONFIG_MAX  4096

struct UsbSound {
    int             fd;
    char            name[16];
    UsbSoundFormat  f;
    int             client;             /* of an Xbox pad */
    bool            speaker;            /* what the game plays on the pad itself */
    uint8_t         seq;
    SoundTap        tap;
    bool            primed;
    uint32_t        part;               /* of a frame, carried from packet to packet */
    unsigned        errors;
    long            t_moved;
    struct usb_fs_endpoint ep[PIECES];
    void           *at[PIECES][PACKETS];
    uint32_t        len[PIECES][PACKETS];
    bool            busy[PIECES];
    uint8_t         data[PIECES][PACKETS][PACKET_MAX];
};

/* ---- the descriptors ------------------------------------------------------- */

static uint32_t le24(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16; }

static int worth(const UsbSoundFormat *f)
{
    return (f->rate == 48000 ? 100 : f->rate == 44100 ? 60 : 40) + (f->bytes == 2 ? 20 : 10);
}

/* Which of ours this alternate setting can do, 0: none. */
static int class1_rate(const uint8_t *d)
{
    static const uint32_t want[] = { 48000, 44100, 32000 };

    for (int w = 0; w < 3; w++) {
        if (!d[7]) {                    /* from, to */
            if (d[0] >= 14 && le24(d + 8) <= want[w] && le24(d + 11) >= want[w]) return (int)want[w];
            continue;
        }
        for (int i = 0; i < d[7] && 8 + 3 * i + 3 <= d[0]; i++)
            if (le24(d + 8 + 3 * i) == want[w]) return (int)want[w];
    }
    return 0;
}

bool usb_sound_find(const uint8_t *cfg, int len, bool high_speed, UsbSoundFormat *best)
{
    UsbSoundFormat f;
    int index = -1, last = -1, sub = 0, channels = 0, version = 1, clock = 0, control = 0;
    bool stream = false, pcm = false;

    memset(best, 0, sizeof(*best));
    memset(&f, 0, sizeof(f));
    for (int i = 0; i + 2 <= len && cfg[i] >= 2 && i + cfg[i] <= len; i += cfg[i]) {
        const uint8_t *d = cfg + i;
        if (d[1] == 0x04 && d[0] >= 9) {
            if (d[2] != last) { index++; last = d[2]; }
            memset(&f, 0, sizeof(f));
            f.iface_index = index;
            f.iface = d[2];
            f.alt = d[3];
            sub = d[5] == 1 ? d[6] : 0;
            version = d[7] == 0x20 ? 2 : 1;
            if (sub == 1) control = d[2];
            stream = sub == 2 && d[3] > 0;
            pcm = false;
            channels = 0;
        } else if (sub == 1 && d[1] == 0x24 && d[0] >= 8 && d[2] == 0x0A) {
            if (!clock) clock = d[3];
        } else if (stream && d[1] == 0x24 && d[0] >= 7 && d[2] == 0x01) {
            if (version == 2) {
                pcm = d[0] >= 16 && d[6] & 1;
                channels = d[0] >= 16 ? d[10] : 0;
            } else {
                pcm = le16(d + 5) == 1;
            }
        } else if (stream && d[1] == 0x24 && d[0] >= 6 && d[2] == 0x02 && d[3] == 1) {
            if (version == 2) {
                f.bytes = d[4];
                f.rate = 48000;
                f.set_rate = 2;
            } else if (d[0] >= 8) {
                channels = d[4];
                f.bytes = d[5];
                f.rate = class1_rate(d);
            }
        } else if (stream && d[1] == 0x05 && d[0] >= 7 && (d[3] & 3) == 1 && !(d[2] & 0x80) && !f.ep) {
            int every = d[6] >= 1 && d[6] <= 4 ? d[6] : 1;
            f.ep = d[2] & 0x0F;
            f.max = (int)(le16(d + 4) & 0x7FF) * (high_speed ? 1 + (int)(le16(d + 4) >> 11 & 3) : 1);
            f.per_ms = high_speed ? 8 >> (every - 1) : 1;
            f.clock = clock;
            f.control_iface = control;
            if (pcm && channels == 2 && (f.bytes == 2 || f.bytes == 3) && f.rate && f.max <= PACKET_MAX &&
                f.max * f.per_ms >= f.rate / 1000 * f.bytes * 2 && (!best->rate || worth(&f) > worth(best)))
                *best = f;
            else
                f.ep = 0;
        } else if (stream && d[1] == 0x25 && d[0] >= 4 && d[2] == 0x01 && version == 1 && d[3] & 1 &&
                   best->ep == f.ep && best->alt == f.alt && best->iface == f.iface) {
            best->set_rate = 1;
        }
    }
    return best->rate != 0;
}

bool usb_sound_find_gip(const uint8_t *cfg, int len, UsbSoundFormat *f)
{
    int index = -1, last = -1;
    bool ours = false;

    memset(f, 0, sizeof(*f));
    for (int i = 0; i + 2 <= len && cfg[i] >= 2 && i + cfg[i] <= len; i += cfg[i]) {
        const uint8_t *d = cfg + i;
        if (d[1] == 0x04 && d[0] >= 9) {
            if (d[2] != last) { index++; last = d[2]; }
            ours = d[5] == 0xFF && d[6] == 0x47 && d[7] == 0xD0 && d[3] > 0;
            f->iface_index = index;
            f->iface = d[2];
            f->alt = d[3];
        } else if (ours && d[1] == 0x05 && d[0] >= 7 && (d[3] & 3) == 1 && !(d[2] & 0x80)) {
            f->ep = d[2] & 0x0F;
            f->max = (int)(le16(d + 4) & 0x7FF);
            f->bytes = 2;
            f->per_ms = 1;
            return true;
        }
    }
    return false;
}

/* ---- the device ------------------------------------------------------------ */

static int request(int fd, int type, int req, int value, int index, uint8_t *data, int len)
{
    struct usb_ctl_request rq;

    memset(&rq, 0, sizeof(rq));
    rq.ucr_data = data;
    rq.ucr_request.bmRequestType = (uint8_t)type;
    rq.ucr_request.bRequest = (uint8_t)req;
    USETW(rq.ucr_request.wValue, value);
    USETW(rq.ucr_request.wIndex, index);
    USETW(rq.ucr_request.wLength, len);
    return ioctl(fd, USB_DO_REQUEST, &rq);
}

static int read_config(int fd, uint8_t *cfg)
{
    struct usb_gen_descriptor gd;

    memset(&gd, 0, sizeof(gd));
    gd.ugd_data = cfg;
    gd.ugd_maxlen = CONFIG_MAX;
    gd.ugd_config_index = 0;
    if (ioctl(fd, USB_GET_FULL_DESC, &gd) != 0)
        return 0;
    return gd.ugd_actlen < CONFIG_MAX ? gd.ugd_actlen : CONFIG_MAX;
}

static bool is_high_speed(int fd, char product[40])
{
    struct usb_device_info di;

    memset(&di, 0, sizeof(di));
    if (ioctl(fd, USB_GET_DEVICEINFO, &di) != 0)
        return false;
    di.udi_product[sizeof(di.udi_product) - 1] = 0;
    if (product)
        snprintf(product, 40, "%s", di.udi_product);
    return di.udi_speed >= USB_SPEED_HIGH;
}

UsbSound *usb_sound_open(const char *name, int client, int rate)
{
    static uint8_t cfg[CONFIG_MAX];
    struct usb_alt_interface alt;
    struct usb_fs_init init;
    struct usb_fs_open op;
    UsbSound *u = calloc(1, sizeof(*u));
    char path[40];
    int len, i, n;
    bool high;

    if (!u)
        return NULL;
    snprintf(path, sizeof(path), "/dev/usb/%s.0", name);
    snprintf(u->name, sizeof(u->name), "%s", name);
    u->fd = open(path, O_RDWR);
    if (u->fd < 0) {
        log_line("usb sound %s: not opened, errno %d", name, errno);
        free(u);
        return NULL;
    }
    high = is_high_speed(u->fd, NULL);
    len = read_config(u->fd, cfg);
    if (client > 0 ? !usb_sound_find_gip(cfg, len, &u->f) : !usb_sound_find(cfg, len, high, &u->f)) {
        log_line("usb sound %s: it has no way in for two channels", name);
        goto fail;
    }
    u->client = client > 0 ? client : 0;
    if (client > 0)
        u->f.rate = rate;
    /* The PS5's own sound driver may have it. */
    i = u->f.iface_index;
    ioctl(u->fd, USB_IFACE_DRIVER_DETACH, &i);
    i = u->f.iface_index;
    ioctl(u->fd, USB_CLAIM_INTERFACE, &i);
    alt.uai_interface_index = (uint8_t)u->f.iface_index;
    alt.uai_alt_index = (uint8_t)u->f.alt;
    if (ioctl(u->fd, USB_SET_ALTINTERFACE, &alt) != 0) {
        log_line("usb sound %s: interface %d setting %d, errno %d", name, u->f.iface, u->f.alt, errno);
        goto fail;
    }
    if (u->f.set_rate) {
        uint8_t r[4];
        put32(r, (uint32_t)u->f.rate);
        i = u->f.set_rate == 1 ? request(u->fd, UT_WRITE_CLASS_ENDPOINT, 0x01, 0x0100, u->f.ep, r, 3)
                               : request(u->fd, UT_WRITE_CLASS_INTERFACE, 0x01, 0x0100, u->f.clock << 8 | u->f.control_iface, r, 4);
        if (i != 0)
            log_line("usb sound %s: rate not taken, errno %d", name, errno);
    }
    n = PIECE_MS * u->f.per_ms;
    for (int p = 0; p < PIECES; p++) {
        for (int k = 0; k < PACKETS; k++)
            u->at[p][k] = u->data[p][k];
        u->ep[p].ppBuffer = u->at[p];
        u->ep[p].pLength = u->len[p];
        u->ep[p].nFrames = (uint32_t)n;
    }
    memset(&init, 0, sizeof(init));
    init.pEndpoints = u->ep;
    init.ep_index_max = PIECES;
    if (ioctl(u->fd, USB_FS_INIT, &init) != 0) {
        log_line("usb sound %s: init, errno %d", name, errno);
        goto fail;
    }
    for (int p = 0; p < PIECES; p++) {
        memset(&op, 0, sizeof(op));
        op.ep_index = (uint8_t)p;
        op.ep_no = (uint8_t)u->f.ep;
        op.max_bufsize = 0;             /* the kernel knows best for these */
        op.max_frames = (uint32_t)n;
        if (ioctl(u->fd, USB_FS_OPEN, &op) != 0) {
            log_line("usb sound %s: endpoint %d, errno %d", name, u->f.ep, errno);
            goto fail;
        }
    }
    u->speaker = client == USB_SOUND_SPEAKER;
    if (u->speaker)
        sound_out_speaker_tap(&u->tap, u->f.rate);
    else
        sound_tap_open(&u->tap, u->f.rate);
    u->t_moved = now_ms();
    log_line("usb sound %s: %d Hz, %d bits, endpoint %d, packets of up to %d bytes, %d a ms", name, u->f.rate,
             8 * u->f.bytes, u->f.ep, u->f.max, u->f.per_ms);
    return u;
fail:
    close(u->fd);
    free(u);
    return NULL;
}

void usb_sound_way(const char *name)
{
    static uint8_t cfg[CONFIG_MAX];
    struct usb_alt_interface alt;
    UsbSoundFormat f;
    char path[40];
    int fd;

    snprintf(path, sizeof(path), "/dev/usb/%s.0", name);
    if ((fd = open(path, O_RDWR)) < 0)
        return;
    if (usb_sound_find_gip(cfg, read_config(fd, cfg), &f)) {
        alt.uai_interface_index = (uint8_t)f.iface_index;
        alt.uai_alt_index = (uint8_t)f.alt;
        if (ioctl(fd, USB_SET_ALTINTERFACE, &alt) != 0)
            log_line("usb sound %s: interface %d setting %d, errno %d", name, f.iface, f.alt, errno);
    } else {
        log_line("usb sound %s: this pad has no interface for sound", name);
    }
    close(fd);
}

/* An Xbox pad's header for a packet of sound; even in length. */
static int gip_header(uint8_t *p, int client, uint8_t seq, int len)
{
    int n = 3;

    p[0] = 0x60;
    p[1] = (uint8_t)(0x20 | client);
    p[2] = seq;
    if (len > 127) {
        p[n++] = (uint8_t)(0x80 | (len & 0x7F));
        p[n++] = (uint8_t)(len >> 7);
    } else {
        p[n++] = (uint8_t)len;
    }
    if (n & 1) {
        p[n - 1] |= 0x80;
        p[n++] = 0;
    }
    return n;
}

static void put_sample(uint8_t *p, float v, int bytes)
{
    int32_t s = (int32_t)(v * (bytes == 2 ? 32767.0f : 8388607.0f));

    p[0] = (uint8_t)s;
    p[1] = (uint8_t)(s >> 8);
    if (bytes == 3)
        p[2] = (uint8_t)(s >> 16);
}

static void fill(UsbSound *u, int piece)
{
    float pcm[2 * (PACKET_MAX / 4)];
    int n = PIECE_MS * u->f.per_ms, step = u->f.bytes * 2;

    for (int k = 0; k < n; k++) {
        uint8_t *p = u->data[piece][k];
        uint32_t whole = u->part + (uint32_t)u->f.rate;         /* in frames times packets a second */
        int per = 1000 * u->f.per_ms, frames = (int)(whole / (uint32_t)per), at = 0;
        u->part = whole % (uint32_t)per;
        if (u->client) {
            if (!++u->seq)
                ++u->seq;                                       /* never 0 */
            at = gip_header(p, u->client, u->seq, frames * step);
        }
        if (at + frames * step > u->f.max || at + frames * step > PACKET_MAX)
            frames = ((u->f.max < PACKET_MAX ? u->f.max : PACKET_MAX) - at) / step;
        /* A little is gathered first: it comes 21 ms at a time. */
        if (!u->primed)
            u->primed = sound_tap_ready(&u->tap) >= u->f.rate * 30 / 1000;
        if (u->primed) {
            if (sound_tap_read(&u->tap, pcm, frames, u->speaker ? sound_out_speaker_gain() : sound_out_gain()) < frames)
                u->primed = false;
        } else {
            memset(pcm, 0, (size_t)frames * 2 * sizeof(*pcm));
        }
        for (int i = 0; i < 2 * frames; i++)
            put_sample(p + at + i * u->f.bytes, pcm[i], u->f.bytes);
        u->len[piece][k] = (uint32_t)(at + frames * step);
    }
}

bool usb_sound_tick(UsbSound *u, long now)
{
    struct usb_fs_complete done;
    struct usb_fs_start st;

    if (!u->speaker)
        sound_out_listens(now);
    sound_tap_hurry(&u->tap, 100, 35);
    for (;;) {
        memset(&done, 0, sizeof(done));
        if (ioctl(u->fd, USB_FS_COMPLETE, &done) != 0) {
            if (errno == ENXIO || errno == ENODEV || errno == EBADF)
                return false;
            break;
        }
        if (done.ep_index >= PIECES)
            continue;
        u->busy[done.ep_index] = false;
        if (u->ep[done.ep_index].status) {
            if (u->errors++ < 3)
                log_line("usb sound %s: status %d", u->name, u->ep[done.ep_index].status);
        } else {
            u->errors = 0;
            u->t_moved = now;
        }
    }
    if (u->errors > 200 || now - u->t_moved > 3000) {
        log_line("usb sound %s: it takes no more", u->name);
        return false;
    }
    for (int p = 0; p < PIECES; p++) {
        if (u->busy[p])
            continue;
        fill(u, p);
        u->ep[p].nFrames = (uint32_t)(PIECE_MS * u->f.per_ms);
        u->ep[p].aFrames = 0;
        u->ep[p].status = 0;
        memset(&st, 0, sizeof(st));
        st.ep_index = (uint8_t)p;
        if (ioctl(u->fd, USB_FS_START, &st) != 0) {
            if (errno == ENXIO || errno == ENODEV || errno == EBADF)
                return false;
            break;
        }
        u->busy[p] = true;
    }
    return true;
}

void usb_sound_close(UsbSound *u, bool give_back)
{
    struct usb_fs_uninit un;
    struct usb_alt_interface alt;
    int none = 0;

    if (!u)
        return;
    memset(&un, 0, sizeof(un));
    ioctl(u->fd, USB_FS_UNINIT, &un);
    alt.uai_interface_index = (uint8_t)u->f.iface_index;
    alt.uai_alt_index = 0;
    ioctl(u->fd, USB_SET_ALTINTERFACE, &alt);
    if (give_back)                      /* as if plugged in anew: the PS5 takes it */
        ioctl(u->fd, USB_DEVICEENUMERATE, &none);
    close(u->fd);
    log_line("usb sound %s: closed", u->name);
    free(u);
}

bool usb_sound_headset(char name[16], char product[40], bool (*skip)(const char *name))
{
    static uint8_t cfg[CONFIG_MAX];
    struct dirent *e;
    bool found = false;
    DIR *d = opendir("/dev");

    if (!d)
        return false;
    while (!found && (e = readdir(d))) {
        char path[40];
        UsbSoundFormat f;
        const char *n = e->d_name + 4;
        int fd, len;
        if (strncmp(e->d_name, "ugen", 4) != 0 || strlen(n) > 14 || skip(n))
            continue;
        snprintf(path, sizeof(path), "/dev/usb/%s.0", n);
        if ((fd = open(path, O_RDWR)) < 0)
            continue;
        struct usb_device_descriptor dd;
        memset(&dd, 0, sizeof(dd));
        /* Sony's own play by themselves, a DualSense's jack too. */
        if (ioctl(fd, USB_GET_DEVICE_DESC, &dd) != 0 || UGETW(dd.idVendor) == 0x054C) {
            close(fd);
            continue;
        }
        bool high = is_high_speed(fd, product);
        len = read_config(fd, cfg);
        found = usb_sound_find(cfg, len, high, &f);
        close(fd);
        if (found)
            snprintf(name, 16, "%s", n);
    }
    closedir(d);
    return found;
}
