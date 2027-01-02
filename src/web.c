/*
 * The panel's web server (see web.h). After PadBridge PS5's web.c (GPL-3.0),
 * with replies that are sent piece by piece instead of waited for.
 */

#include "../include/web.h"
#include "bluetooth/log.h"
#include "bluetooth/util.h"
#include "web_page.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#define CLIENTS      8
#define REQUEST_MAX  4096
#define BODY_MAX     32768
#define LOG_TAIL     16000
#define T_CLIENT     6000       /* ms for a request and its reply */
#define T_REOPEN     3000
#define PIECES       4          /* sent to one client in one round, at most */

typedef struct {
    int     fd;
    long    since;
    int     len;                /* of the request so far; -1: it is being answered */
    char    request[REQUEST_MAX + 1];
    char    head[320];
    size_t  head_len, head_sent;
    char    own[BODY_MAX];      /* the body, unless it is the page itself */
    const unsigned char *body;
    size_t  body_len, body_sent;
} Client;

static WebHooks hooks;
static bool     wanted;
static int      listener = -1;
static long     next_try;
static bool     said_busy;
static Client  *clients;

static void nonblocking(int fd)
{
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
}

/* ---- replies ------------------------------------------------------------- */

static bool keep;                   /* the browser may keep the next reply */

static void reply(Client *c, const char *status, const char *type, const void *body, size_t len, bool gzip)
{
    int n = snprintf(c->head, sizeof(c->head),
                     "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %u\r\n%s"
                     "%sX-Content-Type-Options: nosniff\r\n"
                     "Connection: close\r\n\r\n",
                     status, type, (unsigned)len, gzip ? "Content-Encoding: gzip\r\n" : "",
                     keep ? "" : "Cache-Control: no-store\r\n");
    keep = false;
    c->head_len = (size_t)n;
    c->head_sent = c->body_sent = 0;
    c->body = body;
    c->body_len = len;
    c->len = -1;
}

static void reply_json(Client *c, const char *status, const char *text)
{
    snprintf(c->own, sizeof(c->own), "%s", text);
    reply(c, status, "application/json", c->own, strlen(c->own), false);
}

static void reply_log(Client *c)
{
    size_t n = 0;
    FILE *f = fopen(hooks.log_path, "rb");

    if (f) {
        fseek(f, 0, SEEK_END);
        long size = ftell(f);
        fseek(f, size > LOG_TAIL ? size - LOG_TAIL : 0, SEEK_SET);
        n = fread(c->own, 1, LOG_TAIL, f);
        fclose(f);
    }
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)c->own[i] < 0x20 && c->own[i] != '\n')
            c->own[i] = ' ';
    reply(c, "200 OK", "text/plain; charset=utf-8", c->own, n, false);
}

/* ---- requests ------------------------------------------------------------ */

static bool header(const char *req, const char *name, char *out, size_t max)
{
    size_t nl = strlen(name);

    for (const char *p = strstr(req, "\r\n"); p && p[2] && p[2] != '\r'; p = strstr(p + 2, "\r\n")) {
        const char *line = p + 2;
        if (strncasecmp(line, name, nl) != 0 || line[nl] != ':')
            continue;
        const char *v = line + nl + 1;
        size_t k = 0;
        while (*v == ' ')
            v++;
        while (*v && *v != '\r' && k + 1 < max)
            out[k++] = *v++;
        out[k] = '\0';
        return true;
    }
    return false;
}

/* The page must have been asked for by address. A site on the Internet can give
 * its own name the console's address, and that name is what would come here. */
static bool host_is_address(const char *h)
{
    if (strncmp(h, "localhost", 9) == 0 && (!h[9] || h[9] == ':'))
        return true;
    int parts = 0;
    while (*h >= '0' && *h <= '9') {
        int v = 0, digits = 0;
        while (*h >= '0' && *h <= '9' && digits++ < 3)
            v = v * 10 + (*h++ - '0');
        if (v > 255)
            return false;
        parts++;
        if (*h != '.')
            break;
        h++;
    }
    return parts == 4 && (!*h || *h == ':');
}

static bool peer_is_local(uint32_t a)
{
    return (a >> 24) == 127 || (a >> 24) == 10 || (a >> 20) == 0xAC1 || (a >> 16) == 0xC0A8 || (a >> 16) == 0xA9FE;
}

static bool is_route(const char *path, const char *route)
{
    size_t n = strlen(route);

    return strncmp(path, route, n) == 0 && (!path[n] || path[n] == '?');
}

static void answer(Client *c)
{
    char *method = c->request, *path, *end, value[64];

    if (!(path = strchr(method, ' ')) || !(end = strchr(path + 1, ' '))) {
        reply_json(c, "400 Bad Request", "{\"error\":\"request\"}");
        return;
    }
    bool named = !header(c->request, "Host", value, sizeof(value)) || !host_is_address(value);
    /* Whatever changes something carries a header that no other site can make a
     * browser send here. */
    bool ours = header(c->request, "X-AnyController", value, sizeof(value)) && strcmp(value, "1") == 0;
    *path++ = '\0';
    *end = '\0';

    if (named) {
        reply_json(c, "400 Bad Request", "{\"error\":\"host\"}");
    } else if (strcmp(method, "GET") == 0 && (strcmp(path, "/") == 0 || strncmp(path, "/?", 2) == 0)) {
        reply(c, "200 OK", "text/html; charset=utf-8", web_page, sizeof(web_page), true);
    } else if (strcmp(method, "GET") == 0 && is_route(path, "/start")) {
        /* What the tile in Media opens. The PS5's browser keeps it with the
         * manifest below, and can show it when nothing answers here (found out
         * by OmniPad CE). */
        keep = true;
        reply(c, "200 OK", "text/html; charset=utf-8", web_start, sizeof(web_start), true);
    } else if (strcmp(method, "GET") == 0 && is_route(path, "/kediler.appcache")) {
        static const char manifest[] = "CACHE MANIFEST\n# " WEB_START_SUM "\n\nCACHE:\n/start\n\nNETWORK:\n*\n";
        keep = true;
        reply(c, "200 OK", "text/cache-manifest", manifest, sizeof(manifest) - 1, false);
    } else if (strcmp(method, "GET") == 0 && is_route(path, "/ping")) {
        reply(c, "200 OK", "text/plain", "bitterpanda", 11, false);
    } else if (strcmp(method, "GET") == 0 && is_route(path, "/ping.gif")) {
        static const unsigned char dot[] = { 'G', 'I', 'F', '8', '9', 'a', 1, 0, 1, 0, 0x80, 0, 0, 0, 0, 0, 255, 255, 255,
                                             0x21, 0xF9, 4, 1, 0, 0, 0, 0, 0x2C, 0, 0, 0, 0, 1, 0, 1, 0, 0, 2, 2, 0x44, 1, 0, 0x3B };
        reply(c, "200 OK", "image/gif", dot, sizeof(dot), false);
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/state") == 0) {
        size_t n = hooks.state(c->own, sizeof(c->own));
        reply(c, "200 OK", "application/json", c->own, n, false);
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/log") == 0) {
        reply_log(c);
    } else if (strcmp(method, "GET") == 0 && is_route(path, "/play")) {
        reply(c, "200 OK", "text/html; charset=utf-8", web_play, sizeof(web_play), true);
    } else if (strcmp(method, "GET") == 0 && strncmp(path, "/api/", 5) == 0) {
        char *arg = strchr(path, '?');
        if (arg)
            *arg++ = '\0';
        size_t n = hooks.read ? hooks.read(path + 5, arg ? arg : "", c->own, sizeof(c->own)) : 0;
        if (n)
            reply(c, "200 OK", "application/json", c->own, n, false);
        else
            reply_json(c, "404 Not Found", "{\"error\":\"not found\"}");
    } else if (strcmp(method, "POST") == 0 && strncmp(path, "/api/", 5) == 0) {
        char *arg = strchr(path, '?');
        if (arg)
            *arg++ = '\0';
        if (!ours)
            reply_json(c, "403 Forbidden", "{\"error\":\"forbidden\"}");
        else if (hooks.command(path + 5, arg ? arg : ""))
            reply_json(c, "200 OK", "{\"ok\":true}");
        else
            reply_json(c, "404 Not Found", "{\"error\":\"command\"}");
    } else {
        reply_json(c, "404 Not Found", "{\"error\":\"not found\"}");
    }
}

/* ---- serving ------------------------------------------------------------- */

static void drop(Client *c)
{
    if (c->fd >= 0)
        close(c->fd);
    c->fd = -1;
}

/* False once there is nothing more to do for this client. */
static bool send_some(Client *c)
{
    for (int i = 0; i < PIECES; i++) {
        bool head = c->head_sent < c->head_len;
        const char *p = head ? c->head + c->head_sent : (const char *)c->body + c->body_sent;
        size_t left = head ? c->head_len - c->head_sent : c->body_len - c->body_sent;
        if (!left)
            return false;
        ssize_t k = send(c->fd, p, left > 8192 ? 8192 : left, 0);
        if (k <= 0)
            return k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
        if (head)
            c->head_sent += (size_t)k;
        else
            c->body_sent += (size_t)k;
    }
    return c->head_sent < c->head_len || c->body_sent < c->body_len;
}

static bool serve(Client *c)
{
    if (now_ms() - c->since > T_CLIENT)
        return false;
    if (c->len >= 0) {
        ssize_t k = recv(c->fd, c->request + c->len, (size_t)(REQUEST_MAX - c->len), 0);
        if (k == 0 || (k < 0 && errno != EAGAIN && errno != EWOULDBLOCK))
            return false;
        if (k < 0)
            return true;
        c->len += (int)k;
        c->request[c->len] = '\0';
        if (strstr(c->request, "\r\n\r\n"))
            answer(c);
        else if (c->len >= REQUEST_MAX)
            return false;
        else
            return true;
    }
    return send_some(c);
}

static void open_port(void)
{
    struct sockaddr_in sin;
    int one = 1, fd;

    if (!clients) {
        clients = calloc(CLIENTS, sizeof(*clients));
        if (!clients)
            return;
        for (int i = 0; i < CLIENTS; i++)
            clients[i].fd = -1;
    }
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_port = htons(WEB_PORT);
    sin.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (struct sockaddr *)&sin, sizeof(sin)) != 0 || listen(fd, CLIENTS) != 0) {
        if (!said_busy)
            log_line("web: port %d is taken (errno %d), trying again", WEB_PORT, errno);
        said_busy = true;
        close(fd);
        return;
    }
    nonblocking(fd);
    listener = fd;
    log_line("web: the panel is on port %d", WEB_PORT);
}

void web_open(const WebHooks *h)
{
    hooks = *h;
    wanted = true;
    said_busy = false;
    next_try = 0;
}

void web_poll(void)
{
    long now = now_ms();

    if (!wanted)
        return;
    if (listener < 0) {
        if (now < next_try)
            return;
        next_try = now + T_REOPEN;
        open_port();
        if (listener < 0)
            return;
    }
    for (int i = 0; i < CLIENTS; i++) {
        Client *c = &clients[i];
        if (c->fd < 0) {
            struct sockaddr_in peer;
            socklen_t len = sizeof(peer);
            int fd = accept(listener, (struct sockaddr *)&peer, &len);
            if (fd < 0)
                continue;
            if (!peer_is_local(ntohl(peer.sin_addr.s_addr))) {
                close(fd);
                continue;
            }
            nonblocking(fd);
            c->fd = fd;
            c->since = now;
            c->len = 0;
        }
        if (!serve(c))
            drop(c);
    }
}

void web_close(void)
{
    wanted = false;
    for (int i = 0; clients && i < CLIENTS; i++)
        drop(&clients[i]);
    if (listener >= 0)
        close(listener);
    listener = -1;
}

void web_address(char out[16])
{
    struct sockaddr_in to, me;
    socklen_t len = sizeof(me);
    int fd = socket(AF_INET, SOCK_DGRAM, 0);

    out[0] = '\0';
    if (fd < 0)
        return;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_port = htons(9);
    to.sin_addr.s_addr = htonl(0xC0000201u);    /* a test address: nothing is sent */
    if (connect(fd, (struct sockaddr *)&to, sizeof(to)) == 0 &&
        getsockname(fd, (struct sockaddr *)&me, &len) == 0 && me.sin_addr.s_addr) {
        uint32_t a = ntohl(me.sin_addr.s_addr);
        snprintf(out, 16, "%u.%u.%u.%u", a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255);
    }
    close(fd);
}
