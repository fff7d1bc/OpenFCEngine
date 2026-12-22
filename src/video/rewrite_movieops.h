#ifndef FC_REWRITE_MOVIEOPS_H
#define FC_REWRITE_MOVIEOPS_H
#include <stdint.h>

void fc_guest_movieinit(void);
void fc_guest_movieshutdown(void);
void fc_guest_drainmovieevents(void);
void fc_guest_requestmovie(void);
void fc_guest_stopmovie(void);
void fc_guest_movieactive(void);
void fc_guest_findmediaroot(void);

#endif
