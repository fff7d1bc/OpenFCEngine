#ifndef FC_REWRITE_CLOCKSVC_H
#define FC_REWRITE_CLOCKSVC_H
#include <stdint.h>

void fc_guest_readcounter(void);
void fc_guest_initcounter(void);
void fc_guest_pausecounter(void);
void fc_guest_resumecounter(void);
void fc_guest_playticks(void);
void fc_guest_realticks(void);
void fc_guest_seekcounter(void);
void fc_guest_trunctoi64(void);

/* Raw counter or frequency still present as two words on the guest
   stack. A trace build may override either macro at compile time. */
#ifndef FC_CLOCKSVC_COUNTER
#define FC_CLOCKSVC_COUNTER(top) ((void)0)
#endif
#ifndef FC_CLOCKSVC_FREQUENCY
#define FC_CLOCKSVC_FREQUENCY(top) ((void)0)
#endif
#endif
