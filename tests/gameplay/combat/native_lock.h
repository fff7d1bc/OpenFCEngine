#ifndef FC_NATIVE_LOCK_H
#define FC_NATIVE_LOCK_H
#include <stdint.h>
/* One player lock. Actor references are opaque identifiers. */
enum { FC_LOCK_PLAYER_AIM=160 };
enum { FC_LOCK_RADIUS=0x18000,FC_LOCK_PICK=0xf9ee,FC_LOCK_KEEP=0xe804,
       FC_LOCK_INELIGIBLE=0x20005,FC_LOCK_LOST=0x20001 };
enum { FC_LOCK_CYCLE=0, FC_LOCK_AUTOMATIC=1 };
#endif
