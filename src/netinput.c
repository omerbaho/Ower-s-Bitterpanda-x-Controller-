/*
 * See netinput.h. The messages are PS5 Control Hub's (hub/kbm_netin.h).
 *
 * One PC at a time, from the local network, and only from this program's own
 * page: any other site open in a browser there could otherwise reach the port.
 */

#include "../include/netinput.h"
#include "../include/inputs.h"
#include "../include/notice.h"
#include "../include/web.h"
#include "bluetooth/log.h"
#include "hub/kbm_netin.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

#define SILENCE_US 3000000ULL       /* the page says something every second */
#define RETRY_US   3000000ULL

static int      listener = -1, client = -1;
static bool     talking;            /* past the handshake */
static uint8_t  buf[2048];
static size_t   have;
static uint64_t heard_us, next_us;

static void hang_up(void)
{
    if (client < 0)
        return;
    close(client);
    client = -1;
    have = 0;
    if (talking) {
        talking = false;
        inputs_detach(INPUT_NET);
        notice("Bilgisayarın klavyesi ve faresi ayrıldı");
    }
}

void netinput_drop(void)
{
    hang_up();
    if (listener >= 0)
        close(listener);
    listener = -1;
}

static int nonblocking(int fd)
{
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    return fd;
}

static void open_port(void)
{
    struct sockaddr_in a;
    int one = 1, fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd < 0)
        return;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(KBM_NETIN_PORT);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(fd, 2) != 0) {
        close(fd);
        return;
    }
    listener = nonblocking(fd);
    log_line("netinput: port %d", KBM_NETIN_PORT);
}

static bool local(uint32_t a)
{
    return (a >> 24) == 127 || (a >> 24) == 10 || (a >> 20) == 0xAC1 || (a >> 16) == 0xC0A8 || (a >> 16) == 0xA9FE;
}

/* The value of a header of the request, up to its port. */
static bool host_in(const char *req, const char *name, const char *scheme, char out[48], int *port)
{
    size_t n = strlen(name), k = 0;

    for (const char *l = strchr(req, '\n'); l; l = strchr(l + 1, '\n')) {
        if (strncasecmp(l + 1, name, n) != 0)
            continue;
        l += 1 + n;
        while (*l == ' ')
            l++;
        if (strncmp(l, scheme, strlen(scheme)) != 0)
            return false;
        l += strlen(scheme);
        while (l[k] && l[k] != ':' && l[k] != '\r' && l[k] != '\n' && l[k] != '/' && k + 1 < 48) {
            out[k] = l[k];
            k++;
        }
        out[k] = 0;
        *port = 80;
        if (l[k] == ':')
            sscanf(l + k + 1, "%d", port);
        return k > 0;
    }
    return false;
}

static void answer(const char *text) { (void)!send(client, text, strlen(text), 0); }

static void handshake(uint64_t now)
{
    char key[64], accepted[32], reply[256], host[48], origin[48];
    int host_port, origin_port;

    buf[have] = 0;
    if (!strstr((char *)buf, "\r\n\r\n")) {
        if (have + 1 >= sizeof(buf))
            hang_up();
        return;
    }
    if (!kbm_ws_find_key((char *)buf, key, sizeof(key)) ||
        !host_in((char *)buf, "Host:", "", host, &host_port) ||
        !host_in((char *)buf, "Origin:", "http://", origin, &origin_port) ||
        strcmp(host, origin) != 0 || strspn(host, "0123456789.") != strlen(host) || origin_port != WEB_PORT) {
        answer("HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        hang_up();
        return;
    }
    kbm_ws_accept(key, accepted);
    snprintf(reply, sizeof(reply), "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
             "Connection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n", accepted);
    answer(reply);
    have = 0;
    talking = true;
    heard_us = now;
    inputs_attach(INPUT_NET, 0, 0);
    notice("Bilgisayarın klavyesi ve faresi bağlandı");
}

static void messages(uint64_t now)
{
    KbmWsFrame f;
    int r;

    while ((r = kbm_ws_parse(buf, have, 256, &f)) > 0) {
        uint8_t out[8];
        if (f.opcode == 8) {
            hang_up();
            return;
        }
        if (f.opcode == 1 || f.opcode == 2)
            switch (kbm_net_decode(buf + f.header_len, f.payload_len, out)) {
            case KBM_NET_KEYS:
                inputs_keyboard(INPUT_NET, out, 8, false);
                break;
            case KBM_NET_MOUSE:
                inputs_mouse(INPUT_NET, out, 8, now);
                break;
            default:
                break;
            }
        size_t used = f.header_len + f.payload_len;
        memmove(buf, buf + used, have - used);
        have -= used;
    }
    if (r < 0)
        hang_up();
}

void netinput_poll(uint64_t now)
{
    if (!inputs_net_on()) {
        if (listener >= 0 || client >= 0)
            netinput_drop();
        return;
    }
    if (listener < 0) {
        if (now < next_us)
            return;
        next_us = now + RETRY_US;
        open_port();
        if (listener < 0)
            return;
    }
    if (client < 0) {
        struct sockaddr_in peer;
        socklen_t len = sizeof(peer);
        int one = 1, fd = accept(listener, (struct sockaddr *)&peer, &len);

        if (fd < 0)
            return;
        if (!local(ntohl(peer.sin_addr.s_addr))) {
            close(fd);
            return;
        }
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        client = nonblocking(fd);
        have = 0;
        heard_us = now;
    }
    for (int i = 0; i < 4 && client >= 0; i++) {
        ssize_t n = recv(client, buf + have, sizeof(buf) - 1 - have, 0);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            break;
        if (n <= 0) {
            hang_up();
            return;
        }
        have += (size_t)n;
        heard_us = now;
        if (talking)
            messages(now);
        else
            handshake(now);
    }
    if (client >= 0 && now - heard_us > SILENCE_US)
        hang_up();
}
