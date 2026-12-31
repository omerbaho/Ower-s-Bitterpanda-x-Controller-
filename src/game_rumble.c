#include "../include/game_rumble.h"
#include "bluetooth/log.h"

#include <dlfcn.h>
#include <string.h>
#include <unistd.h>
#include <ps5/kernel.h>

int32_t scePadInit(void);
int32_t scePadSetProcessPrivilege(int32_t privilege);
int32_t scePadVirtualDeviceGetRemoteSetting(int32_t handle, void *setting);

#define SLOTS     10        /* the wireless pads and those on the cable */
#define FLOOR     110       /* weaker than this, the motor does not turn */
#define HOLD_MS   150       /* games pulse for tens of ms: too short to be felt */
#define MAX_FAILS 50

typedef struct { uint8_t level[2]; long until[2]; } Hold;

static Hold hold[SLOTS];
static enum { UNTRIED, READY, OFF } state;
static int fails;
static bool worked, seen;

static uint8_t lift(uint8_t v)
{
    return v ? (uint8_t)(FLOOR + (unsigned)(v - 1) * (255u - FLOOR) / 254u) : 0;
}

/* The same steps, in the same order, as AnyPad and OmniPad: credentials,
 * libSceMbus (libScePad imports it), scePadInit, privilege. */
static bool prepare(void)
{
    static const char *const mbus[] = { "/system/common/lib/libSceMbus.sprx", "libSceMbus.sprx" };
    uint8_t caps[16];
    void *lib = NULL;
    int32_t r;

    memset(caps, 0xFF, sizeof(caps));
    if (kernel_set_ucred_authid(getpid(), 0x3800000000010003ull) != 0 ||
        kernel_set_ucred_caps(getpid(), caps) != 0)
        log_line("rumble: credentials not raised, trying anyway");
    for (int i = 0; i < 2 && !lib; i++)
        lib = dlopen(mbus[i], RTLD_NOW | RTLD_GLOBAL);
    if (!lib) {
        log_show("rumble: off, libSceMbus is missing");
        return false;
    }
    if ((r = scePadInit()) != 0) {
        log_show("rumble: off, scePadInit %#x", (unsigned)r);
        return false;
    }
    if ((r = scePadSetProcessPrivilege(1)) != 0)
        log_line("rumble: scePadSetProcessPrivilege %#x", (unsigned)r);
    return true;
}

int game_rumble_status(void)
{
    return state == OFF ? -1 : seen ? 2 : worked ? 1 : 0;
}

void game_rumble_reset(int slot)
{
    if (slot >= 0 && slot < SLOTS)
        memset(&hold[slot], 0, sizeof(hold[slot]));
}

bool game_rumble_read(int slot, int32_t handle, long now, uint8_t *strong, uint8_t *weak)
{
    static uint8_t setting[256];
    Hold *h;
    int32_t r;

    if (slot < 0 || slot >= SLOTS || state == OFF)
        return false;
    if (state == UNTRIED)
        state = prepare() ? READY : OFF;
    if (state == OFF)
        return false;

    memset(setting, 0, sizeof(setting));
    if ((r = scePadVirtualDeviceGetRemoteSetting(handle, setting)) != 0) {
        /* A new virtual pad may need a moment. */
        if (++fails == MAX_FAILS && !worked) {
            log_show("rumble: the PS5 does not tell it (%#x)", (unsigned)r);
            state = OFF;
        }
        return false;
    }
    if (!worked)
        log_show("rumble: the PS5 can be asked for it");
    worked = true;
    if (!seen && (setting[3] || setting[4])) {
        seen = true;
        log_show("rumble: first from a game (%u, %u)", setting[3], setting[4]);
    }

    /* Each motor keeps a level for HOLD_MS unless a stronger one comes. */
    h = &hold[slot];
    for (int i = 0; i < 2; i++) {
        uint8_t in = lift(setting[3 + i]);
        if (in > h->level[i] || now >= h->until[i]) {
            h->level[i] = in;
            h->until[i] = now + (in ? HOLD_MS : 0);
        }
    }
    *strong = h->level[0];
    *weak = h->level[1];
    return true;
}
