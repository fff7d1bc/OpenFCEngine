#ifndef FC_REWRITE_HEAPSVC_H
#define FC_REWRITE_HEAPSVC_H
#include <stdint.h>

void fc_guest_heaprequest(void);
void fc_guest_heapretry(void);
void fc_guest_heapblock(void);
void fc_guest_heaprelease(void);
void fc_guest_exitlock(void);
void fc_guest_exitunlock(void);
void fc_guest_exitappend(void);
void fc_guest_registerexit(void);
void fc_guest_exitarray(void);
void fc_guest_heapzero(void);
void fc_guest_heapnotify(void);
void fc_guest_smallresize(void);
void fc_guest_heapresize(void);
void fc_guest_heapbytes(void);

#endif
