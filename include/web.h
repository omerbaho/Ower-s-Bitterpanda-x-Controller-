/*
 * The panel at http://<console>:8095/: what is going on, in one page.
 *
 * Served from the main loop: nothing here waits, neither for a request nor for
 * a slow browser, so no controller's input is held up. Only the local network
 * gets an answer.
 */
#ifndef WEB_H
#define WEB_H

#include <stdbool.h>
#include <stddef.h>

#define WEB_PORT 8095

typedef struct {
    /* Writes the state as JSON, at most max bytes; returns its length. */
    size_t (*state)(char *out, size_t max);
    /* A button of the page: false if there is no such command. */
    bool (*command)(const char *name, const char *arg);
    /* Something else to read, by its name in /api/: 0 if there is no such thing. */
    size_t (*read)(const char *name, const char *arg, char *out, size_t max);
    const char *log_path;
} WebHooks;

/* Opens the port, and tries again by itself while another payload holds it. */
void web_open(const WebHooks *hooks);
void web_poll(void);
void web_close(void);

/* The console's address on the local network, "" if it has none. */
void web_address(char out[16]);

#endif
