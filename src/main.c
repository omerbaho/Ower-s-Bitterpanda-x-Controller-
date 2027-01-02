/*
 * AnyController — main entry point.
 *
 * Uses the /dev/hid virtual pad API to register external controllers
 * as DualSense devices at the PS5 system level.
 */

#include "../include/trigger_fx.h"
#include "../include/sound_out.h"
#include "../include/usb_sound.h"
#include "../include/anycontroller.h"
#include "../include/controller.h"
#include "../include/notice.h"
#include "../include/vpad.h"
#include "../include/web.h"
#include "../include/transport/usb.h"
#include "../include/controllers/usb_hid.h"
#include "../include/controllers/wheel.h"
#include "../include/inputs.h"
#include "../include/netinput.h"
#include "../include/wheel_mix.h"
#include "../include/game_watch.h"
#include "../include/transport/bluetooth.h"
#include "../include/tile.h"
#include "bluetooth/log.h"
#include "bluetooth/ps5_power.h"
#include "bluetooth/suspend.h"
#include "bluetooth/util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <fcntl.h>
#include <time.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/sysctl.h>
#include <sys/user.h>

#include <ps5/klog.h>

#define PID_FILE        "/data/anycontroller.pid"
/* What process lists such as Payload Manager's show; at most 19 characters.
 * Up to 0.3.0 the loader's own name for every payload was kept. */
#define PROCESS_NAME    "bitterpanda-x.elf"
#define FORMER_NAME     "anycontroller.elf"     /* before it was renamed: replaced all the same */
#define OLD_NAME        "payload.elf"
#define SCAN_EVERY_N    12  /* frames between USB rescans (~100ms) */

/* Stopping. Payload Manager asks with SIGTERM and kills the process 1.5 seconds
 * later, so everything has to be over by then: whatever goes on when the signal
 * comes gets STOP_NOTICE_MS to end, the controllers are switched off and the
 * chip is put back by STOP_WORK_MS, and at STOP_MAX_MS the process leaves
 * whatever it is doing. All from the signal. */
#define STOP_NOTICE_MS  250
#define STOP_WORK_MS    1100
#define STOP_MAX_MS     1350

/* How long to wait for a replaced instance to exit. Versions up to 0.4.1-beta.8
 * took up to 10 seconds. */
#define TAKEOVER_MS     12000

static Controller controllers[MAX_CONTROLLERS];
#define PORTS 2
#define KBM_SLOT MAX_CONTROLLERS        /* the keyboard and mouse, together one pad */
static Vpad      *vpads[MAX_CONTROLLERS + 1][PORTS];
/* Where each virtual pad stands among the BT_USB_PADS shown and rumbled, -1: none. */
static int        units[MAX_CONTROLLERS + 1][PORTS] = { { -1, -1 }, { -1, -1 }, { -1, -1 }, { -1, -1 }, { -1, -1 } };

static volatile bool running = true;
static bool awake = true;

static volatile long stop_asked_ms;     /* 0: not yet */

static void signal_handler(int sig)
{
    const struct itimerval end = { { 0, 0 }, { STOP_MAX_MS / 1000, STOP_MAX_MS % 1000 * 1000 } };

    (void)sig;
    if (stop_asked_ms)
        return;                 /* asked twice: the time is not started again */
    stop_asked_ms = now_ms();
    stop_limit = stop_asked_ms + STOP_NOTICE_MS;
    running = false;
    setitimer(ITIMER_REAL, &end, NULL);
}

static uint64_t get_time_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + ts.tv_nsec / 1000;
}

static bool is_payload_process(pid_t pid)
{
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, pid};
    struct kinfo_proc kp;
    size_t len = sizeof(kp);
    memset(&kp, 0, sizeof(kp));
    /* The PS5 kinfo_proc is larger than the SDK's, so sysctl reports ENOMEM
     * but still fills the leading fields; check those instead of the result. */
    sysctl(mib, 4, &kp, &len, NULL, 0);
    return kp.ki_pid == pid &&
           (strcmp(kp.ki_comm, PROCESS_NAME) == 0 || strcmp(kp.ki_comm, FORMER_NAME) == 0 ||
            strcmp(kp.ki_comm, OLD_NAME) == 0);
}

/* The pid in PID_FILE, 0 if there is none. Used in signal handlers. */
static int recorded_pid(void)
{
    char text[16] = {0};
    int pid = 0, fd = open(PID_FILE, O_RDONLY);

    if (fd < 0)
        return 0;
    if (read(fd, text, sizeof(text) - 1) > 0)
        for (const char *p = text; *p >= '0' && *p <= '9'; p++)
            pid = pid * 10 + (*p - '0');
    close(fd);
    return pid;
}

/* Says that the payload stopped, once, whichever way it does. Not when a new
 * copy takes over: that one has a message of its own. */
static void say_stopped(void)
{
    static volatile bool said;
    int pid = recorded_pid();

    if (said || (pid && pid != getpid()))
        return;
    said = true;
    notice_last(APP_NAME " durdu");
}

/* Record our own pid, then stop a previously deployed instance so two copies
 * don't fight over the same USB device. In this order, so that it can tell that
 * it is being replaced. */
static void take_over_previous_instance(void)
{
    int old = recorded_pid();
    FILE *f = fopen(PID_FILE, "w");

    if (f) {
        fprintf(f, "%d\n", getpid());
        fclose(f);
    }
    if (old > 0 && old != getpid() && is_payload_process(old)) {
        klog_printf("[AnyController] stopping previous instance pid=%d\n", old);
        kill(old, SIGTERM);
        for (int i = 0; running && i < TAKEOVER_MS / 20 && kill(old, 0) == 0; i++)
            usleep(20000);
    }
}

#define RETRY_BACKOFF_US  2000000ULL
#define RESUME_GRACE_US   3000000ULL
#define KEEPALIVE_US      1000000ULL

typedef struct {
    uint64_t last_keepalive_us;   /* 0: just attached */
    uint64_t grace_deadline_us;   /* nonzero: USB gone, vpad kept until then */
    bool     refused;             /* the virtual pad took no input last time */
    uint8_t  motors[PORTS][2];    /* as last sent */
    uint64_t motors_us[PORTS];
    bool     paused;              /* a wheel that made way for a real DualSense */
    bool     combo_done;
    uint64_t combo_us;            /* Create and Options are held since */
    bool     heard;               /* a wheel's input has come: it may be silent while nothing moves */
    uint64_t alone_us;            /* ... and it has had no pad to go with since */
} Slot;

static Slot      slots[MAX_CONTROLLERS];
static uint64_t  next_attach_us;
static bool      vpad_failure_notified;

/* ---- headphones on the cable: in a pad's jack, or by themselves ------------- */

#define PHONES_USB     MAX_CONTROLLERS          /* USB headphones, taken over if that is chosen */
#define PHONES_GONE_MS 600                      /* a loose plug is no end */
#define SPEAKER_GONE_MS 20000                   /* the next sound comes soon: not opened anew for each */
#define PHONES_SCAN_MS 2000

static struct {
    UsbSound *u;
    char      name[16];
    long      there_ms, retry_ms;
    int       failed;
    bool      told, speaker;
} phones[MAX_CONTROLLERS + 1];

static void phones_stop(int i, bool give_back)
{
    usb_sound_close(phones[i].u, give_back);
    memset(&phones[i], 0, sizeof(phones[i]));
    sound_out_shows(i, NULL, NULL);
}

/* Devices that are not to be taken for USB headphones. */
static bool phones_skip(const char *name)
{
    for (int i = 0; i < MAX_CONTROLLERS; i++) {
        const UsbDevice *dev = usb_device(controllers[i].fd);
        if (controllers[i].state == CTRL_STATE_CONNECTED && dev && strcmp(dev->name, name) == 0 &&
            (controllers[i].driver->type != CTRL_TYPE_GENERIC_HID || usb_hid_is_ds4(dev->vendor_id, dev->product_id)))
            return true;
    }
    return false;
}

static void phones_pads(long now)
{
    for (int i = 0; i < MAX_CONTROLLERS; i++) {
        Controller *ctrl = &controllers[i];
        const UsbDevice *dev = usb_device(ctrl->fd);
        int client = -1, rate = 0;

        if (ctrl->state == CTRL_STATE_CONNECTED && dev && ctrl->driver->phones)
            client = ctrl->driver->phones(ctrl, now, &rate);
        if (client >= 0 && !sound_out_jacks())
            client = -1;
        bool there = client >= 0 || client == USB_SOUND_SPEAKER;
        if (phones[i].u && there && phones[i].speaker != (client == USB_SOUND_SPEAKER))
            there = false;                          /* plugged in or out meanwhile */
        else if (there)
            phones[i].there_ms = now;
        if (phones[i].u) {
            bool runs = usb_sound_tick(phones[i].u, now);
            if (runs && phones[i].speaker && client >= 0) {     /* headphones were plugged in */
                phones_stop(i, false);
                phones[i].retry_ms = now + 50;
            } else if (!runs || now - phones[i].there_ms > (phones[i].speaker ? SPEAKER_GONE_MS : PHONES_GONE_MS)) {
                bool told = phones[i].told && client >= 0;
                phones_stop(i, false);
                phones[i].told = told;
                phones[i].retry_ms = now + 1000;
            }
        } else if (there && now >= phones[i].retry_ms && phones[i].failed < 5) {
            phones[i].u = usb_sound_open(dev->name, client, rate);
            phones[i].retry_ms = now + 3000;
            if (!phones[i].u) {
                phones[i].failed++;
                continue;
            }
            phones[i].speaker = client == USB_SOUND_SPEAKER;
            if (phones[i].speaker)
                continue;
            sound_out_shows(i, usb_hid_is_ds4(dev->vendor_id, dev->product_id) ? "ds4" : client ? "xbox" : "pad",
                            usb_hid_is_ds4(dev->vendor_id, dev->product_id) ? "DualShock 4" : ctrl->driver->name);
            if (!phones[i].told)
                notice("Kulaklık kolda bulundu. Ses oradan da gelecek");
            phones[i].told = true;
        } else if (!there) {
            phones[i].failed = 0;
            phones[i].told = false;
        }
    }
}

static void phones_usb(long now)
{
    const int i = PHONES_USB;
    char product[40] = "";

    if (phones[i].u && !sound_out_usb()) {
        phones_stop(i, true);
    } else if (phones[i].u) {
        if (!usb_sound_tick(phones[i].u, now)) {
            phones_stop(i, false);
            phones[i].retry_ms = now + 1000;
            notice("USB kulaklık ayrıldı");
        }
    } else if (sound_out_usb() && now >= phones[i].retry_ms) {
        phones[i].retry_ms = now + PHONES_SCAN_MS;
        if (usb_sound_headset(phones[i].name, product, phones_skip) &&
            (phones[i].u = usb_sound_open(phones[i].name, 0, 0))) {
            sound_out_shows(i, "usb", product);
            notice("USB kulaklık bağlandı");
        }
    }
}

static void phones_tick(void)
{
    long now = now_ms();

    phones_pads(now);
    phones_usb(now);
    sound_out_poll(now);
}

static void release_usb(int i)
{
    Controller *ctrl = &controllers[i];
    phones_stop(i, false);
    if (ctrl->driver && ctrl->driver->cleanup)
        ctrl->driver->cleanup(ctrl);
    usb_close_device(ctrl->fd);
    const ControllerDriver *drv = ctrl->driver;
    memset(ctrl, 0, sizeof(*ctrl));
    ctrl->driver = drv;   /* remembered so a resume only matches the same type */
    ctrl->fd = -1;
    ctrl->state = CTRL_STATE_DISCONNECTED;
}

/* A virtual pad for one socket of the controller in slot i. */
static bool add_vpad(int i, int port)
{
    int u = 0;
    bool taken[BT_USB_PADS] = { false };

    for (int c = 0; c <= KBM_SLOT; c++)
        for (int p = 0; p < PORTS; p++)
            if (units[c][p] >= 0)
                taken[units[c][p]] = true;
    while (u < BT_USB_PADS && taken[u])
        u++;
    if (u == BT_USB_PADS || !(vpads[i][port] = vpad_create(VPAD_DEFAULT_USER)))
        return false;
    units[i][port] = u;
    return true;
}

/* What it is, for the panel and the motors. */
static void show_usb(int i, int port, const NormalizedInput *in)
{
    Controller *ctrl = &controllers[i];
    const UsbDevice *dev = usb_device(ctrl->fd);
    char name[24];

    if (!vpads[i][port] || !dev || !ctrl->driver)
        return;
    if (ctrl->driver->ports > 1)
        snprintf(name, sizeof(name), "%s %d", ctrl->driver->name, port + 1);
    else
        snprintf(name, sizeof(name), "%s", ctrl->driver->name);
    bt_usb_pad(units[i][port], vpads[i][port]->handle, name, dev->vendor_id, dev->product_id,
               ctrl->driver->rumbles ? ctrl->driver->rumbles(ctrl)
                                     : ctrl->driver->rumble != NULL || ctrl->driver->build_output != NULL, in);
}

static void send_motors(int i, int port, uint8_t large, uint8_t small)
{
    Controller *ctrl = &controllers[i];
    uint8_t out[64];

    if (ctrl->driver->rumble) {
        ctrl->driver->rumble(ctrl, port, large, small);
    } else if (ctrl->driver->build_output) {
        int len = ctrl->driver->build_output(ctrl, large, small, 0, 0, 0, out, sizeof(out));
        if (len > 0)
            usb_write_report(ctrl->fd, out, len);
    }
}

/* Sent when they change, and again now and then while they run. */
static void drive_motors(int i, uint64_t now)
{
    Slot *st = &slots[i];

    for (int p = 0; p < PORTS; p++) {
        uint8_t large, small;

        if (!vpads[i][p])
            continue;
        bt_usb_motors(units[i][p], &large, &small);
        if (large == st->motors[p][0] && small == st->motors[p][1] &&
            (!(large || small) || now - st->motors_us[p] < (controllers[i].driver->refresh_ms ? controllers[i].driver->refresh_ms : 500) * 1000ULL))
            continue;
        st->motors[p][0] = large;
        st->motors[p][1] = small;
        st->motors_us[p] = now;
        send_motors(i, p, large, small);
    }
}

/* ---- a wheel that goes with a controller ----------------------------------- */

#define WHEEL_ALONE_US  1500000ULL      /* its controller may be back in a moment */
#define WHEEL_IDLE_US   30000000ULL     /* nobody drives: it may go with another one */

static struct {
    int      slot;                      /* the wheel's, -1: it goes with none */
    Vpad    *with;
    uint64_t touched_us;
    int      angle;
    WheelMix m;
} join = { .slot = -1 };

static void wheel_mixed(NormalizedInput *in) { wheel_mix_apply(&join.m, in); }

static void wheel_leaves(int i)
{
    Vpad *with = join.with;

    if (join.slot != i)
        return;
    join.slot = -1;
    join.with = NULL;
    vpad_mix(NULL, NULL);
    vpad_again(with);                   /* without what the wheel held */
    inputs_driving(false);
}

/* True: its input went to a controller's virtual pad. False: it needs its own, and has
 * it, or will soon. */
static bool wheel_joins(int i, const NormalizedInput *in, bool fresh, uint64_t now)
{
    Vpad *other = inputs_wheel_joins() && !slots[i].paused ? vpad_in_use(vpads[i][0], NULL) : NULL;
    int angle = wheel_angle(), turned = angle > join.angle ? angle - join.angle : join.angle - angle;

    if (!other || (join.slot >= 0 && join.slot != i)) {
        wheel_leaves(i);
        wheel_plays_with("", vpads[i][0] != NULL);
        return false;
    }
    if (join.slot < 0) {
        join.slot = i;
        join.with = NULL;
    }
    if (in->l2_analog > 30 || in->r2_analog > 30 || turned > 10) {
        join.touched_us = now;
        join.angle = angle;
    }
    if (!join.with || !join.with->active ||
        (other != join.with && other->used > join.with->used && now - join.touched_us > WHEEL_IDLE_US)) {
        vpad_mix(NULL, NULL);
        vpad_again(join.with);
        join.with = other;
        join.touched_us = now;
        join.angle = angle;
        wheel_mix_reset(&join.m, angle);
        if (vpads[i][0]) {
            vpad_destroy(vpads[i][0]);
            vpads[i][0] = NULL;
            bt_usb_pad(units[i][0], -1, "", 0, 0, false, NULL);
            units[i][0] = -1;
        }
        log_line("wheel: goes with %s", bt_pad_name(other->handle));
        notice("Direksiyon %s ile birlikte çalışıyor. Gaza basınca sürüşe geçer", bt_pad_name(other->handle));
        fresh = true;
    }
    bool was = join.m.driving;
    wheel_mix_step(&join.m, in, &join.with->last, angle, inputs_drive_known(), inputs_in_menu(), now);
    if (was != join.m.driving) {
        inputs_driving(join.m.driving);
        fresh = true;
    }
    vpad_mix(join.with, wheel_mixed);
    if (fresh)
        vpad_again(join.with);
    wheel_plays_with(bt_pad_name(join.with->handle), join.m.driving);
    slots[i].alone_us = 0;
    return true;
}

static void drop_slot(int i, const char *why)
{
    wheel_leaves(i);
    klog_printf("[AnyController] slot %d: %s\n", i, why);
    for (int p = 0; p < PORTS; p++) {
        if (controllers[i].state == CTRL_STATE_CONNECTED && vpads[i][p] &&
            (slots[i].motors[p][0] || slots[i].motors[p][1]))
            send_motors(i, p, 0, 0);
        if (vpads[i][p]) {
            vpad_destroy(vpads[i][p]);
            vpads[i][p] = NULL;
            bt_usb_pad(units[i][p], -1, "", 0, 0, false, NULL);
            units[i][p] = -1;
        }
    }
    release_usb(i);
    controllers[i].driver = NULL;
    memset(&slots[i], 0, sizeof(slots[i]));
}

static void submit_neutral(int i)
{
    NormalizedInput idle;
    memset(&idle, 0, sizeof(idle));
    idle.left_stick_x = idle.left_stick_y = 128;
    idle.right_stick_x = idle.right_stick_y = 128;
    for (int p = 0; p < PORTS; p++)
        if (vpads[i][p])
            vpad_submit_input(vpads[i][p], &idle);
}

/* USB vanished: keep the virtual DualSense registered for a moment so a
 * short controller re-enumeration doesn't look like an unplug to the PS5. */
static void begin_grace(int i, uint64_t now)
{
    klog_printf("[AnyController] slot %d: USB lost, holding DualSense for %llu ms\n",
                i, (unsigned long long)(RESUME_GRACE_US / 1000));
    wheel_leaves(i);
    release_usb(i);
    submit_neutral(i);
    slots[i].heard = false;
    slots[i].grace_deadline_us = now + RESUME_GRACE_US;
    slots[i].last_keepalive_us = 0;
}

static void expire_grace(uint64_t now)
{
    for (int i = 0; i < MAX_CONTROLLERS; i++) {
        if (slots[i].grace_deadline_us && now >= slots[i].grace_deadline_us) {
            const char *name = controllers[i].driver ? controllers[i].driver->name : "Controller";
            notice("%s bağlantısı kesildi", name);
            drop_slot(i, "did not come back");
        }
    }
}

static int pick_slot(const ControllerDriver *drv)
{
    for (int i = 0; i < MAX_CONTROLLERS; i++)
        if (slots[i].grace_deadline_us && controllers[i].driver == drv)
            return i;
    for (int i = 0; i < MAX_CONTROLLERS; i++)
        if (controllers[i].state != CTRL_STATE_CONNECTED &&
            !slots[i].grace_deadline_us && !vpads[i][0] && !vpads[i][1] &&
            (vpad_available() || (drv == wheel_get_driver() && inputs_wheel_joins())))
            return i;
    return -1;
}

static void attach_new_controllers(void)
{
    if (get_time_us() < next_attach_us)
        return;

    for (;;) {
        Controller found;
        memset(&found, 0, sizeof(found));
        found.fd = -1;
        if (usb_open_next_controller(&found) != 0)
            return;

        int i = pick_slot(found.driver);
        if (i < 0) {
            klog_printf("[AnyController] no free slot for %s\n", found.driver->name);
            usb_close_device(found.fd);
            next_attach_us = get_time_us() + RETRY_BACKOFF_US;
            return;
        }

        Controller *ctrl = &controllers[i];
        bool resuming = slots[i].grace_deadline_us != 0;
        *ctrl = found;
        ctrl->slot = i;

        if (ctrl->driver->init(ctrl) != 0) {
            release_usb(i);
            if (!resuming)
                ctrl->driver = NULL;
            return;
        }
        if (ctrl->driver->setup && ctrl->driver->setup(ctrl) != 0) {
            klog_printf("[AnyController] slot %d: setup failed, will retry\n", i);
            release_usb(i);
            if (!resuming)
                ctrl->driver = NULL;
            next_attach_us = get_time_us() + RETRY_BACKOFF_US;
            return;
        }

        if (resuming) {
            slots[i].grace_deadline_us = 0;
            ctrl->state = CTRL_STATE_CONNECTED;
            klog_printf("[AnyController] slot %d: %s resumed\n", i, ctrl->driver->name);
            for (int p = 0; p < PORTS; p++)
                show_usb(i, p, NULL);
            continue;
        }

        /* An adapter for two has no pad until a button is pressed on one. */
        if (ctrl->driver->ports > 1) {
            ctrl->state = CTRL_STATE_CONNECTED;
            notice("%s bağlandı (USB). Koldaki bir tuşa bas", ctrl->driver->name);
            continue;
        }

        /* A wheel goes with the controller that is there. */
        if (ctrl->driver == wheel_get_driver() && inputs_wheel_joins() && vpad_in_use(NULL, NULL)) {
            ctrl->state = CTRL_STATE_CONNECTED;
            continue;
        }

        if (!add_vpad(i, 0)) {
            klog_printf("[AnyController] vpad_create failed errno=%d\n", errno);
            drop_slot(i, "no virtual pad");
            next_attach_us = get_time_us() + RETRY_BACKOFF_US;
            if (!vpad_failure_notified) {
                vpad_failure_notified = true;
                notice(APP_NAME ": sanal kol oluşturulamadı");
            }
            return;
        }

        ctrl->state = CTRL_STATE_CONNECTED;
        klog_printf("[AnyController] slot %d: %s -> vpad handle=%d\n",
                    i, ctrl->driver->name, vpads[i][0]->handle);
        show_usb(i, 0, NULL);
        if (ctrl->driver == wheel_get_driver())
            notice("Direksiyon bağlandı. Oyun tepki vermezse DualSense'i kapat");
        else
            notice("%s bağlandı (USB)", ctrl->driver->name);
    }
}

/* Periodic output report, like SDL/hid-nintendo keep sending: with the motors as
 * they are, so that it does not stop them. */
static void send_keepalive(int i)
{
    Controller *ctrl = &controllers[i];
    uint8_t out[64];

    if (!ctrl->driver->build_output)
        return;
    int len = ctrl->driver->build_output(ctrl, slots[i].motors[0][0], slots[i].motors[0][1], 0, 0, 0,
                                         out, sizeof(out));
    if (len > 0)
        usb_write_report(ctrl->fd, out, len);
}

/* Diagnosis: what a pad on the cable really sends, in the panel's log. */
static void diag_report(int i, const Controller *ctrl, const uint8_t *r, int n, uint64_t now)
{
    static uint8_t last[MAX_CONTROLLERS][16];
    static uint64_t at[MAX_CONTROLLERS];
    static int lines[MAX_CONTROLLERS], fd[MAX_CONTROLLERS];
    const UsbDevice *dev = usb_device(ctrl->fd);
    char hex[3 * 32 + 1];
    int k, len = n < 16 ? n : 16;

    if (!dev)
        return;
    if (fd[i] != ctrl->fd + 1) {
        fd[i] = ctrl->fd + 1;
        lines[i] = 0;
        memset(last[i], 0, sizeof(last[i]));
        log_line("TANI usb %04x:%04x driver \"%s\" descriptor %d bytes", dev->vendor_id, dev->product_id,
                 ctrl->driver->name, dev->report_desc_len);
        for (int d = 0; d < dev->report_desc_len; d += 32) {
            for (k = 0; k < 32 && d + k < dev->report_desc_len; k++)
                snprintf(hex + 3 * k, 4, "%02x ", dev->report_desc[d + k]);
            log_line("TANI desc %d: %s", d, hex);
        }
    }
    if (lines[i] >= 200 || now - at[i] < 300000 || !memcmp(last[i], r, (size_t)len))
        return;
    memset(last[i], 0, sizeof(last[i]));
    memcpy(last[i], r, (size_t)len);
    at[i] = now;
    lines[i]++;
    for (k = 0; k < len; k++)
        snprintf(hex + 3 * k, 4, "%02x ", r[k]);
    log_line("TANI rapor (%d): %s", n, hex);
}

/* Create and Options held for a second on a wheel: its pad goes, for a real
 * DualSense to play, or comes back. The game gets neither while both are held. */
static void wheel_combo(int i, NormalizedInput *in, uint64_t now)
{
    Slot *st = &slots[i];

    if (!in->create || !in->options) {
        st->combo_us = 0;
        st->combo_done = false;
        return;
    }
    in->create = in->options = false;
    if (!st->combo_us)
        st->combo_us = now;
    if (st->combo_done || now - st->combo_us < 1000000)
        return;
    st->combo_done = true;
    if (!st->paused) {
        st->paused = true;
        if (vpads[i][0]) {
            vpad_destroy(vpads[i][0]);
            vpads[i][0] = NULL;
            bt_usb_pad(units[i][0], -1, "", 0, 0, false, NULL);
            units[i][0] = -1;
        }
        notice("Direksiyon duraklatıldı. DualSense'i PS tuşuyla aç");
    } else if ((inputs_wheel_joins() && vpad_in_use(NULL, NULL)) || add_vpad(i, 0)) {
        st->paused = false;
        notice("Direksiyon geri geldi. DualSense'i kapat");
    } else {
        notice("Direksiyon için yer yok: önce bir kolu kapat");
    }
}

static bool pressed(const NormalizedInput *in)
{
    return in->cross || in->circle || in->square || in->triangle || in->l1 || in->r1 ||
           in->options || in->create || in->ps_button;
}

static void poll_slot(int i, uint64_t now)
{
    Controller *ctrl = &controllers[i];
    Slot *st = &slots[i];
    uint8_t buf[64];
    NormalizedInput input[PORTS];
    bool have[PORTS] = { false, false };

    if (!st->last_keepalive_us)
        st->last_keepalive_us = now;

    /* Drain everything queued; the controller can report faster than we poll. */
    for (;;) {
        int n = usb_read_report(ctrl->fd, buf, sizeof(buf));
        if (n < 0) {
            klog_printf("[AnyController] slot %d: read failed errno=%d\n", i, errno);
            begin_grace(i, now);
            return;
        }
        if (n == 0)
            break;
        diag_report(i, ctrl, buf, n, now);
        const UsbDevice *from = usb_device(ctrl->fd);
        bool plain = from && ctrl->driver->ports <= 1 && ctrl->driver != wheel_get_driver();
        if (plain && units[i][0] >= 0)
            bt_usb_raw(units[i][0], from->vendor_id, from->product_id, buf, n);
        int each = ctrl->driver->report_len > 0 ? ctrl->driver->report_len : n;
        for (int at = 0; at < n; at += each) {
            NormalizedInput one;
            memset(&one, 0, sizeof(one));
            if (ctrl->driver->parse_input(ctrl, buf + at, n - at < each ? n - at : each, &one) != 0 ||
                one.port >= PORTS)
                continue;
            input[one.port] = one;
            have[one.port] = true;
            if (ctrl->driver->ports > 1 && !vpads[i][one.port] && pressed(&one) && add_vpad(i, one.port))
                notice("%s %d. kol bağlandı (USB)", ctrl->driver->name, one.port + 1);
        }
    }

    if (ctrl->driver == wheel_get_driver()) {
        /* Some wheels are silent while nothing moves: the last report counts on. */
        bool fresh = have[0];
        if (fresh)
            ctrl->input = input[0];
        st->heard |= fresh;
        have[0] = fresh || st->combo_us;
        input[0] = ctrl->input;
        if (have[0])
            wheel_combo(i, &input[0], now);
        if (st->heard) {
            NormalizedInput whole = input[0];
            inputs_pedals(&whole);
            if (wheel_joins(i, &whole, fresh, now)) {
                have[0] = false;
            } else if (!vpads[i][0] && !st->paused) {
                if (!st->alone_us)
                    st->alone_us = now;
                if (now - st->alone_us > WHEEL_ALONE_US && add_vpad(i, 0)) {
                    st->alone_us = 0;
                    notice("Direksiyon artık kendi başına bir kol");
                }
            }
        }
    }
    for (int p = 0; p < PORTS; p++) {
        if (!have[p] || !vpads[i][p])
            continue;
        input[p].timestamp_us = now;
        const UsbDevice *dev = usb_device(ctrl->fd);
        if (dev && units[i][p] >= 0 && ctrl->driver->ports <= 1 && ctrl->driver != wheel_get_driver())
            bt_usb_taught(units[i][p], dev->vendor_id, dev->product_id, &input[p]);
        NormalizedInput told = input[p];    /* as the panel's button choice has it */
        if (dev && units[i][p] >= 0)
            bt_usb_remap(units[i][p], dev->vendor_id, dev->product_id, &told);
        if (ctrl->driver == wheel_get_driver())
            inputs_pedals(&told);
        bool refused = vpad_submit_input(vpads[i][p], &told) != 0;
        if (refused && !st->refused)
            klog_printf("[AnyController] slot %d: input refused errno=%d\n", i, errno);
        st->refused = refused;
        show_usb(i, p, &input[p]);
    }
    drive_motors(i, now);

    if (now - st->last_keepalive_us >= KEEPALIVE_US) {
        st->last_keepalive_us = now;
        send_keepalive(i);
    }
}

/* ---- keyboard and mouse ---------------------------------------------------- */

#define KBM_EVERY_US    4000ULL         /* a mouse is finer than a stick */
#define KBM_SCAN_US     1000000ULL
#define KBM_KEEP_US     100000ULL       /* right after taking them */
#define KBM_KEEP_FOR_US 1500000ULL
#define KBM_KEEP_LATER  5000000ULL
#define KBM_SILENT_US   20000000ULL
#define KBM_SETTLE_US   5000000ULL      /* the PS5 is taking them back */

static uint64_t kbm_scan_us, kbm_taken_us;
static unsigned kbm_keys, kbm_moves;    /* reports since then */

static void kbm_drop_pad(void)
{
    if (!vpads[KBM_SLOT][0])
        return;
    vpad_destroy(vpads[KBM_SLOT][0]);
    vpads[KBM_SLOT][0] = NULL;
    bt_usb_pad(units[KBM_SLOT][0], -1, "", 0, 0, false, NULL);
    units[KBM_SLOT][0] = -1;
}

/* Those on the cable. Returns how many there were. */
static int kbm_unplug(bool give_back)
{
    int n = 0;

    for (int i = 0; i < USB_KBM_MAX; i++)
        if (usb_kbm(i)) {
            usb_kbm_close(i, give_back);
            inputs_detach(i);
            n++;
        }
    return n;
}

static void kbm_let_go(bool give_back)
{
    kbm_unplug(give_back);
    netinput_drop();
    kbm_drop_pad();
}

/* False: it is gone. */
static bool kbm_read(int i, uint64_t now)
{
    UsbKbm *u = usb_kbm(i);
    uint8_t r[64];
    int n;

    for (int k = 0; u->kb_fd >= 0 && k < 16; k++) {
        if ((n = usb_read_report(u->kb_fd, r, sizeof(r))) < 0)
            return false;
        if (!n)
            break;
        inputs_keyboard(i, r, n, u->mouse_fd >= 0);
        kbm_keys++;
    }
    for (int k = 0; u->mouse_fd >= 0 && k < 16; k++) {
        if ((n = usb_read_report(u->mouse_fd, r, sizeof(r))) < 0)
            return false;
        if (!n)
            break;
        inputs_mouse(i, r, n, now);
        kbm_moves++;
    }
    return true;
}

/* The PS5 lets go of them slowly, or takes them back: looked at often at first. */
static void kbm_keep(uint64_t now)
{
    static uint64_t next_us;
    static bool stuck_told, silent_told;
    bool mouse = false;

    if (now < next_us || !kbm_taken_us)
        return;
    next_us = now + (now - kbm_taken_us < KBM_KEEP_FOR_US ? KBM_KEEP_US : KBM_KEEP_LATER);
    for (int i = 0; i < USB_KBM_MAX; i++) {
        if (!usb_kbm(i))
            continue;
        mouse |= usb_kbm(i)->mouse_fd >= 0;
        if (!usb_kbm_keep(i) && !stuck_told) {
            stuck_told = true;
            notice("PS5 klavyeyi ya da fareyi bırakmıyor. Çıkarıp yeniden tak");
        }
    }
    if (mouse && !silent_told && now - kbm_taken_us > KBM_SILENT_US && kbm_keys >= 40 && !kbm_moves) {
        silent_told = true;
        notice("Fareden veri gelmiyor. Takılıysa F8'e bas");
    }
}

/* F6: away, so that a real DualSense can play, and back. F8: opened anew.
 * True: the pad is to come back now. */
static bool kbm_requests(uint64_t now)
{
    int asked = inputs_asked();

    if (asked & INPUT_RECONNECT) {
        kbm_unplug(false);
        inputs_release_far();
        kbm_scan_us = now;              /* the pad stays meanwhile */
        notice("Klavye ve fare yeniden bağlanıyor");
    }
    if (!(asked & INPUT_PAUSE))
        return false;
    inputs_set_paused(!inputs_paused());
    if (!inputs_paused())
        return true;
    kbm_drop_pad();
    notice("Klavye ve fare duraklatıldı. DualSense'i PS tuşuyla aç. Dönmek için F6");
    return false;
}

static void kbm_tick(uint64_t now)
{
    static uint64_t next_us, gone_us;
    static bool no_pad_told, explained;
    NormalizedInput in;
    int i;

    if (now < next_us)
        return;
    next_us = now + KBM_EVERY_US - 500;
    game_watch_tick();
    netinput_poll(now);
    const char *words = inputs_say();
    if (words)
        notice("%s", words);
    if (!inputs_cable_on() && kbm_unplug(true)) {
        kbm_scan_us = now + KBM_SETTLE_US;
        notice("Klavye ve fare PS5'e geri verildi");
    }
    if (!inputs_kbm_on()) {
        inputs_idle(now);
        if (vpads[KBM_SLOT][0]) {
            kbm_drop_pad();
            inputs_set_paused(false);
        }
        inputs_asked();
        return;
    }
    if (inputs_cable_on() && now >= kbm_scan_us) {
        kbm_scan_us = now + KBM_SCAN_US;
        while ((i = usb_kbm_open()) >= 0) {
            const UsbKbm *u = usb_kbm(i);
            inputs_attach(i, u->vendor_id, u->product_id);
            log_line("usb %s: %04x:%04x taken as%s%s", u->name, u->vendor_id, u->product_id,
                     u->kb_fd >= 0 ? " keyboard" : "", u->mouse_fd >= 0 ? " mouse" : "");
            if (!vpads[KBM_SLOT][0])
                notice("%s alındı. Bir tuşa bas%s",
                       u->kb_fd >= 0 && u->mouse_fd >= 0 ? "Klavye ve fare" : u->kb_fd >= 0 ? "Klavye" : "Fare",
                       explained ? "" : ". PS5'in 'bağlantı kesildi' demesi normal");
            explained = true;
            kbm_taken_us = now;
            kbm_keys = kbm_moves = 0;
        }
    }
    for (i = 0; i < USB_KBM_MAX; i++)
        if (usb_kbm(i) && !kbm_read(i, now)) {
            usb_kbm_close(i, false);
            inputs_detach(i);
            if (!inputs_devices())
                inputs_set_paused(false);
        }
    if (!inputs_kbm_on())
        return;                         /* F12 just now */
    kbm_keep(now);
    bool back = kbm_requests(now);

    bool down = inputs_frame(now, &in);
    if (inputs_devices()) {
        gone_us = 0;
    } else if (vpads[KBM_SLOT][0]) {    /* unplugged for a moment, or for good */
        if (!gone_us)
            gone_us = now;
        if (now - gone_us > RESUME_GRACE_US) {
            kbm_drop_pad();
            notice("Klavye ve fare bağlantısı kesildi");
            return;
        }
    }
    if (inputs_paused())
        return;
    if (!vpads[KBM_SLOT][0]) {
        if (!(down || back) || !inputs_devices())
            return;
        if (!add_vpad(KBM_SLOT, 0)) {
            if (!no_pad_told)
                notice("Klavye ve fare için yer yok: önce bir kolu kapat");
            no_pad_told = true;
            return;
        }
        no_pad_told = false;
        notice("Klavye ve fare bağlandı. Oyun tepki vermezse DualSense'i kapat");
    }
    vpad_submit_input(vpads[KBM_SLOT][0], &in);
    bt_usb_pad(units[KBM_SLOT][0], vpads[KBM_SLOT][0]->handle, "Klavye ve fare", 0, KBM_PID, false, &in);
}

/* The wheels' switch in the panel was changed: what is held is opened anew, with
 * the other driver, or left to the PS5. */
static void follow_wheel_setting(void)
{
    static int was = -1;
    int on = inputs_wheel_on();

    if (was == on)
        return;
    if (was >= 0) {
        for (int i = 0; i < MAX_CONTROLLERS; i++) {
            const UsbDevice *dev = usb_device(controllers[i].fd);
            if (controllers[i].state != CTRL_STATE_CONNECTED || !dev || !dev->wheel.mode)
                continue;
            if (!on)
                usb_give_back(controllers[i].fd);
            drop_slot(i, "wheel setting changed");
        }
        usb_rescan();
        next_attach_us = get_time_us() + (on ? 0 : RETRY_BACKOFF_US);
    }
    was = on;
}

/* One round of USB work, at most every POLL_INTERVAL_US. Also called by the
 * Bluetooth host while it waits for the chip. */
static void service_usb(void)
{
    static uint64_t next_us;
    static unsigned frame;

    notice_tick();

    uint64_t now = get_time_us();
    if (!running || !awake)
        return;
    kbm_tick(now);
    if (now < next_us)
        return;
    /* A little early, so a sleep of one interval never lands just before it. */
    next_us = now + POLL_INTERVAL_US - 500;

    follow_wheel_setting();
    if (frame++ % SCAN_EVERY_N == 0)
        attach_new_controllers();

    for (int i = 0; i < MAX_CONTROLLERS; i++)
        if (controllers[i].state == CTRL_STATE_CONNECTED)
            poll_slot(i, now);
    expire_grace(now);
    phones_tick();
    {
        uint8_t l2, r2;
        bool pad = vpad_triggers(&l2, &r2);
        trigger_fx_poll(now_ms(), pad, l2, r2);
    }
}

/* The time to stop is over, whatever still goes on. The virtual pads outlive
 * the process, so they go first; the kernel frees the rest. */
static void stop_timeout(int sig)
{
    (void)sig;
    vpad_shutdown();
    bt_emergency();
    say_stopped();
    _exit(0);
}

/* Controllers are only served while the console is awake. On the way to rest
 * mode everything is let go of, and picked up again once it has been awake for
 * a moment. A console whose state cannot be read counts as awake. */
static bool console_awake(void)
{
    static suspend_t power = { SUS_ACTIVE, 0 };
    static uint64_t next_us;

    uint64_t now = get_time_us();
    if (now >= next_us) {
        next_us = now + (uint64_t)suspend_poll_ms(&power) * 1000;
        switch (suspend_step(&power, power_state(), (long)(now / 1000))) {
        case SUS_DO_SUSPEND:
            klog_printf("[AnyController] rest mode: letting go of every controller\n");
            awake = false;      /* before bt_sleep, which calls service_usb while it waits */
            for (int i = 0; i < MAX_CONTROLLERS; i++)
                if (controllers[i].state == CTRL_STATE_CONNECTED || vpads[i][0] || vpads[i][1])
                    drop_slot(i, "rest mode");
            kbm_let_go(false);
            phones_stop(PHONES_USB, true);
            trigger_fx_stop();
            bt_sleep();
            sound_out_stop();
            break;
        case SUS_DO_RESUME:
            klog_printf("[AnyController] awake again\n");
            bt_wake();
            break;
        default:
            break;
        }
    }
    awake = power.state == SUS_ACTIVE;
    return awake;
}

/* Says on the screen that the payload crashed. */
static void on_crash(int sig)
{
    signal(sig, SIG_DFL);
    vpad_shutdown();
    bt_emergency();
    notice_last(APP_NAME " çöktü (%d). Dosyayı tekrar gönder", sig);
    raise(sig);
}

int main(void)
{
    /* On the PS5 the main thread's name is the process's. */
    if (syscall(SYS_thr_set_name, -1, PROCESS_NAME) != 0)
        klog_printf("[AnyController] could not set the process name, errno=%d\n", errno);

    signal(SIGALRM, stop_timeout);
    signal(SIGINT,  signal_handler);
    signal(SIGTERM, signal_handler);
    signal(SIGQUIT, signal_handler);
    /* These would end the process without a word when the connection that the
     * payload was sent through goes away. */
    signal(SIGHUP,  SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    const int crashes[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGSYS };
    for (size_t i = 0; i < sizeof(crashes) / sizeof(crashes[0]); i++)
        signal(crashes[i], on_crash);

    klog_printf("[AnyController] === Starting v%s (pid %d) ===\n", ANYCONTROLLER_VERSION, getpid());

    take_over_previous_instance();
    controller_drivers_init();

    if (vpad_init() != 0) {
        klog_printf("[AnyController] /dev/hid open failed errno=%d\n", errno);
        notice_last(APP_NAME " başlayamadı: /dev/hid açılamadı");
        unlink(PID_FILE);
        return 1;
    }

    usb_init();
    memset(controllers, 0, sizeof(controllers));
    for (int i = 0; i < MAX_CONTROLLERS; i++)
        controllers[i].fd = -1;

    char address[16];
    web_address(address);
    if (running && address[0])
        notice(APP_NAME " hazır. Panel: http://%s:%d", address, WEB_PORT);
    else if (running)
        notice(APP_NAME " hazır. Kolu eşleştirme moduna al");

    const BtHooks bt_hooks = { notice, service_usb };
    bt_init(&bt_hooks);         /* opens the log, too */

    /* Before the first controller, which changes what this process may do. */
    tile_install(false);
    for (int i = 0; i < 100 && running && tile_busy(); i++) {
        notice_tick();
        usleep(50000);
    }

    while (running) {
        uint64_t frame_start = get_time_us();

        notice_tick();
        tile_poll(notice);
        if (!console_awake()) {
            usleep(100000);
            continue;
        }
        service_usb();
        if (bt_poll(4))
            continue;
        uint64_t elapsed = get_time_us() - frame_start;
        if (elapsed < POLL_INTERVAL_US)
            usleep(POLL_INTERVAL_US - elapsed);
    }

    klog_printf("[AnyController] shutting down\n");
    stop_limit = stop_asked_ms + STOP_WORK_MS;
    if (notice_quiet())
        say_stopped();          /* else at the end: too close to the last message, it could be dropped */
    for (int i = 0; i < MAX_CONTROLLERS; i++)
        if (controllers[i].state == CTRL_STATE_CONNECTED || vpads[i][0] || vpads[i][1])
            drop_slot(i, "shutdown");
    kbm_let_go(true);
    inputs_shutdown();
    trigger_fx_stop();
    phones_stop(PHONES_USB, true);
    bt_shutdown();
    sound_out_stop();
    vpad_shutdown();
    usb_shutdown();
    while (!notice_quiet() && now_ms() < stop_asked_ms + STOP_WORK_MS)
        usleep(10000);
    say_stopped();
    if (recorded_pid() == getpid())
        unlink(PID_FILE);
    return 0;
}
