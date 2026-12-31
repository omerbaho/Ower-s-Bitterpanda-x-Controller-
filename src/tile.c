/*
 * The panel's tile in Media (see tile.h).
 *
 * How, from OmniPad CE's launcher.c (Spaced1127) and AnyPad PS5's ps5_apps.c
 * (elmonomalvad0), both GPL-3.0: a folder with param.json and icon0.png under
 * /user/app, category 65536 and a deeplinkUri, registered with sceAppInstUtil.
 *
 * Firmware 13.60 and newer lack sceAppInstUtilAppInstallTitleDir, and a payload
 * that imports what is not there never starts. So nothing of that library is
 * imported: it is loaded here, and AppInstallAll is used where the other is
 * missing.
 */

#include "../include/tile.h"
#include "../include/anycontroller.h"
#include "../include/web.h"
#include "bluetooth/log.h"
#include "tile_icon.h"

#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef APP_ROOT
#define APP_ROOT   "/user/app"
#endif
#ifndef MARK_PATH
#define MARK_PATH  "/data/anycontroller/tile.txt"
#endif
#define TITLE_ID   "OWBP00001"
#define APP_DIR    APP_ROOT "/" TITLE_ID
#define PARAM_PATH APP_DIR "/sce_sys/param.json"
#define ICON_PATH  APP_DIR "/sce_sys/icon0.png"

enum { WORKING = 1, FAILED, THERE, ADDED };

static volatile int  state;         /* written last by the thread */
static volatile bool working;
static bool          said;
static char          story[160];    /* for the log: the thread does not write to it */
static int           last_error;
static pthread_t     thread;
static bool          started;       /* and not joined yet */
static bool          failed_before;

static const char param[] =
    "{\n"
    "  \"applicationCategoryType\": 65536,\n"
    "  \"titleId\": \"" TITLE_ID "\",\n"
    "  \"deeplinkUri\": \"http://127.0.0.1:8095/start\",\n"
    "  \"localizedParameters\": {\n"
    "    \"defaultLanguage\": \"en-US\",\n"
    "    \"en-US\": { \"titleName\": \"" APP_NAME "\" },\n"
    "    \"tr-TR\": { \"titleName\": \"" APP_NAME "\" }\n"
    "  }\n"
    "}\n";
_Static_assert(WEB_PORT == 8095, "the tile's link names the port");

static uint32_t sum(uint32_t h, const void *data, size_t n)
{
    const uint8_t *p = data;

    while (n--)
        h = (h ^ *p++) * 16777619u;
    return h;
}

/* ---- what happened last time --------------------------------------------- */

static void mark(const char *word, uint32_t what)
{
    FILE *f = fopen(MARK_PATH, "wb");

    if (!f)
        return;
    fprintf(f, "%s %08x\n", word, (unsigned)what);
    fclose(f);
}

/* The word, if it was about this very tile. */
static bool marked(const char *word, uint32_t what)
{
    char line[64] = "", want[64];
    FILE *f = fopen(MARK_PATH, "rb");

    if (!f)
        return false;
    if (!fgets(line, sizeof(line), f))
        line[0] = '\0';
    fclose(f);
    snprintf(want, sizeof(want), "%s %08x\n", word, (unsigned)what);
    return strcmp(line, want) == 0;
}

/* ---- the files ----------------------------------------------------------- */

static bool same(const char *path, const void *data, size_t n)
{
    struct stat st;
    bool equal = false;

    if (stat(path, &st) != 0 || (size_t)st.st_size != n)
        return false;
    FILE *f = fopen(path, "rb");
    unsigned char *old = malloc(n);
    if (f && old)
        equal = fread(old, 1, n, f) == n && memcmp(old, data, n) == 0;
    free(old);
    if (f)
        fclose(f);
    return equal;
}

static bool put(const char *path, const void *data, size_t n)
{
    FILE *f = fopen(path, "wb");

    if (!f)
        return false;
    bool ok = fwrite(data, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}

static bool folder(const char *path)
{
    return mkdir(path, 0755) == 0 || errno == EEXIST;
}

static bool files_in_place(void)
{
    return same(PARAM_PATH, param, sizeof(param) - 1) && same(ICON_PATH, tile_icon, sizeof(tile_icon));
}

static bool write_files(void)
{
    return folder(APP_ROOT) && folder(APP_DIR) && folder(APP_DIR "/sce_sys") &&
           put(PARAM_PATH, param, sizeof(param) - 1) && put(ICON_PATH, tile_icon, sizeof(tile_icon));
}

/* ---- the PS5's installer --------------------------------------------------- */

static bool fail(int error, const char *what)
{
    last_error = error;
    snprintf(story, sizeof(story), "tile: %s (%#x)", what, (unsigned)error);
    return false;
}

static bool add(void)
{
    static const char *const paths[] = { "libSceAppInstUtil.sprx", "/system/common/lib/libSceAppInstUtil.sprx" };
    struct stat st;
    void *lib = NULL;
    int (*init)(void), (*one)(const char *, const char *, void *), (*all)(void *), (*uninstall)(const char *);
    int r;

    for (int i = 0; i < 2 && !lib; i++)
        lib = dlopen(paths[i], RTLD_NOW);
    if (!lib)
        return fail(0, "libSceAppInstUtil does not load");
    *(void **)&init = dlsym(lib, "sceAppInstUtilInitialize");
    *(void **)&one = dlsym(lib, "sceAppInstUtilAppInstallTitleDir");
    *(void **)&all = dlsym(lib, "sceAppInstUtilAppInstallAll");
    *(void **)&uninstall = dlsym(lib, "sceAppInstUtilAppUnInstall");
    if (!init || (!one && !all))
        return fail(0, "this firmware has no installer for it");
    if ((r = init()) != 0)
        return fail(r, "sceAppInstUtilInitialize");
    /* A tile keeps the link and the picture it was added with. The files go
     * with it, so they are written after that. */
    if (stat(PARAM_PATH, &st) == 0 && uninstall)
        uninstall(TITLE_ID);
    if (!write_files())
        return fail(errno, "its files cannot be written");
    r = one ? one(TITLE_ID, APP_ROOT "/", NULL) : all(NULL);
    if (r != 0)
        return fail(r, one ? "AppInstallTitleDir" : "AppInstallAll");
    snprintf(story, sizeof(story), "tile: added to Media (%s)", one ? "AppInstallTitleDir" : "AppInstallAll");
    return true;
}

static void *work(void *arg)
{
    uint32_t what = *(uint32_t *)arg;

    mark("trying", what);           /* read at the next start, should this one end here */
    bool ok = add();
    mark(ok ? "added" : "failed", what);
    state = ok ? ADDED : FAILED;
    working = false;
    return NULL;
}

/* ---- public -------------------------------------------------------------- */

static void finish(void)
{
    if (started && !working)
        pthread_join(thread, NULL);     /* it has nothing left to do */
    started = started && working;
}

void tile_install(bool again)
{
    static uint32_t what;

    if (working)
        return;
    finish();
    said = false;
    story[0] = '\0';
    what = sum(sum(2166136261u, param, sizeof(param) - 1), tile_icon, sizeof(tile_icon));
    if (!again && marked("added", what) && files_in_place()) {
        state = THERE;
        return;
    }
    if (!again && marked("trying", what)) {
        state = FAILED;
        failed_before = true;
        snprintf(story, sizeof(story), "tile: adding it did not end well last time, left alone");
        return;
    }
    failed_before = !again && marked("failed", what);
    working = true;
    state = WORKING;
    if (pthread_create(&thread, NULL, work, &what) != 0) {
        working = false;
        state = FAILED;
        snprintf(story, sizeof(story), "tile: no thread for it");
        return;
    }
    started = true;
}

bool tile_busy(void)
{
    return working;
}

void tile_poll(void (*notify)(const char *fmt, ...))
{
    if (working || said || !state)
        return;
    said = true;
    finish();
    if (story[0])
        log_line("%s", story);
    if (state == ADDED)
        notify(APP_NAME " ana ekrana eklendi: Medya bölümüne bak");
    else if (state == FAILED && !failed_before)
        notify("Ana ekrana simge eklenemedi (%#x). Kollar ve panel çalışmaya devam eder", (unsigned)last_error);
}

const char *tile_status(void)
{
    return state == WORKING ? "busy" : state == FAILED ? "failed" : state ? "ok" : "";
}
