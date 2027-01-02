/*
 * See game_watch.h. The three functions of libSceSystemService and how they answer
 * are known from PS5 Control Hub (its kbm_bridge.c) and websrv. They are looked up
 * while running, so that a console without them only does without this.
 *
 * The questions go to another process and may take a moment, so a thread asks them.
 * It uses nothing of the SDK's kernel functions, which are for one thread alone:
 * the look-up, which does, is done here in the main one.
 */

#include "../include/game_watch.h"
#include "../include/inputs.h"
#include "../include/tile.h"
#include "bluetooth/log.h"
#include "hub/kbm_config.h"

#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#include <ps5/kernel.h>

#define EVERY_US   250000
#define BLIP       12           /* rounds without a game before it counts as closed */

static int (*running_app)(void);
static int (*title_of_app)(int app, char *title);
static int (*focused_app)(void *status, void *spare);
static int (*app_info)(pid_t pid, void *info);

typedef struct { char title[12]; int focus; } Seen;

static Seen          seen[2];
static volatile int  shown = -1;        /* which of the two is complete */
static volatile bool wanted;

static void find_app_info(void)
{
    static const uint32_t kernels[] = { 0x2001, 0x1 };
    static int tries;

    for (int i = 0; i < 2 && !app_info && tries < 6; i++, tries++)
        *(intptr_t *)&app_info = kernel_dynlib_dlsym(-1, kernels[i], "sceKernelGetAppInfo");
}

/* For trigger_fx.c and hub/kbm_gta6_rawaim.c (see the Makefile). In the main thread. */
int game_app_info(pid_t pid, void *info);
int game_app_info(pid_t pid, void *info)
{
    find_app_info();                    /* the watch itself only runs with a keyboard */
    return app_info ? app_info(pid, info) : -1;
}

static void *watch(void *arg)
{
    static unsigned char a[1024] __attribute__((aligned(16))), b[1024] __attribute__((aligned(16)));
    char last[12] = "";
    int empty = 0, no_focus = 0;

    (void)arg;
    for (;; usleep(EVERY_US)) {
        char t[64] = { 0 };
        int app, next = shown == 0 ? 1 : 0, id;

        if (!wanted)
            continue;
        app = running_app();
        if (app <= 0 || title_of_app(app, t) != 0)
            t[0] = 0;
        t[sizeof(t) - 1] = 0;
        if (!kbm_valid_title_id(t))
            t[0] = 0;
        if (t[0]) {
            empty = 0;
            memcpy(last, t, sizeof(last) - 1);
        } else if (++empty >= BLIP) {
            last[0] = 0;
        }
        memcpy(seen[next].title, last, sizeof(last));
        seen[next].focus = -1;
        if (t[0] && focused_app && no_focus < 3) {
            memset(a, 0, sizeof(a));
            memset(b, 0, sizeof(b));
            if (focused_app(a, b) == 0) {
                memcpy(&id, a, sizeof(id));
                seen[next].focus = id == app;
                no_focus = 0;
            } else {
                no_focus++;
            }
        }
        shown = next;
    }
    return NULL;
}

static bool start(void)
{
    static const char *const paths[] = { "libSceSystemService.sprx", "/system/common/lib/libSceSystemService.sprx" };
    pthread_t thread;
    void *lib = NULL;

    find_app_info();
    for (int i = 0; i < 2 && !lib; i++)
        lib = dlopen(paths[i], RTLD_NOW);
    if (lib) {
        *(void **)&running_app = dlsym(lib, "sceSystemServiceGetAppIdOfRunningBigApp");
        *(void **)&title_of_app = dlsym(lib, "sceSystemServiceGetAppTitleId");
        *(void **)&focused_app = dlsym(lib, "sceSystemServiceGetAppFocusedAppStatus");
    }
    log_line("game watch: library %d, app %d, title %d, focus %d, info %d", lib != NULL, running_app != NULL,
             title_of_app != NULL, focused_app != NULL, app_info != NULL);
    return running_app && title_of_app && pthread_create(&thread, NULL, watch, NULL) == 0;
}

void game_watch_tick(void)
{
    static int state;                   /* 0 not begun, 1 runs, -1 cannot */
    static int last = -1;

    wanted = inputs_watch();
    if (!wanted || state < 0)
        return;
    if (!state) {
        if (tile_busy())                /* it uses the kernel functions, too */
            return;
        state = start() ? 1 : -1;
        return;
    }
    if (shown == last || shown < 0)
        return;
    last = shown;
    inputs_game(seen[last].title, seen[last].focus);
}
