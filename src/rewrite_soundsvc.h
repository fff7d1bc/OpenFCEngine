#ifndef FC_REWRITE_SOUNDSVC_H
#define FC_REWRITE_SOUNDSVC_H
#include <stdint.h>

void fc_guest_sound_row_has_priority(void);
void fc_guest_soundreserve(void);
void fc_guest_soundfind(void);
void fc_guest_soundregister(void);
void fc_guest_soundvariant(void);
void fc_guest_soundlevel(void);
void fc_guest_soundrefresh(void);
void fc_guest_soundlaunch(void);
void fc_guest_soundprefix(void);
void fc_guest_soundrequest(void);
void fc_guest_soundevent(void);
void fc_guest_soundsuppress(void);
void fc_guest_soundrepeat(void);
void fc_guest_soundpoint(void);
void fc_guest_soundloop(void);
void fc_guest_soundfollow(void);
void fc_guest_soundenable(void);
void fc_guest_soundflush(void);
void fc_guest_soundclear(void);
void fc_guest_soundtick(void);

#endif
