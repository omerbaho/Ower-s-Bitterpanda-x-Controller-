/* The keyboard and mouse of a PC on the network: it opens /play on the panel's
 * port, and that page sends what it sees over a WebSocket to this one. */
#ifndef NETINPUT_H
#define NETINPUT_H

#include <stdint.h>

/* Serves it while inputs_net_on(), and waits for nothing. */
void netinput_poll(uint64_t now_us);
void netinput_drop(void);

#endif
