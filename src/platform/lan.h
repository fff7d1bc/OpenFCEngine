#ifndef FC_LAN_H
#define FC_LAN_H

#include <stdint.h>

/* Rules identity is common to desktop builds of the same source. */
uint64_t fc_lan_rules(void);

/* IP bytes are in network order. IPv4 uses the first four, then zeros.
   Scope is the local interface index for scoped link-local IPv6, else 0.
   Scope, family (4 or 6) and ports are host-order numbers. */
typedef struct {
    uint8_t bytes[16];
    uint32_t scope;
    uint32_t family;
} FcLanAddress;

/* The caller owns a nonblocking UDP socket per available family until
   close. Port zero requests ephemeral ports. Open returns NULL on failure. */
void *fc_lan_open(uint16_t port);
void fc_lan_close(void *handle);

/* Send returns 1 for success, 0 for busy, -2 for an unavailable family
   or route. Receive publishes the sender only for a complete, nonempty
   datagram and returns its size, or 0 for no usable packet. Both return
   -1 on a fatal error. */
int fc_lan_send(void *handle,const FcLanAddress *ip,uint16_t port,const uint8_t *data,uint32_t size);
int fc_lan_recv(void *handle,FcLanAddress *ip,uint16_t *port,uint8_t *data,uint32_t capacity);

/* Distinct active addresses excluding loopback. Returns the number
   written (at most capacity) or -1 on enumeration failure. */
int fc_lan_addresses(void *handle,FcLanAddress *ips,uint32_t capacity);

/* Resolve copies the name and returns NULL if the lookup cannot start.
   Poll returns 0 while pending, a positive number of distinct answers
   (at most capacity), or -1 on failure. The caller must cancel once,
   even after completion. Cancel never waits for the system resolver. */
void *fc_lan_resolve(const char *name);
int fc_lan_poll(void *query,FcLanAddress *ips,uint32_t capacity);
void fc_lan_cancel(void *query);

#endif
