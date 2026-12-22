#ifndef FC_REWRITE_LOCK_H
#define FC_REWRITE_LOCK_H
#include <stdint.h>
void fc_guest_lock_range(void);
void fc_guest_lock_scan(void);
void fc_guest_lock_acquire(void);
void fc_guest_lock_retain(void);
#endif
