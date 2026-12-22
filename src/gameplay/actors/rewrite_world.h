#ifndef FC_REWRITE_WORLD_H
#define FC_REWRITE_WORLD_H
#include <stdint.h>

void fc_guest_liftstep(void);
void fc_guest_liftqueue(void);
void fc_guest_resume_liftqueue_0(void);
void fc_guest_resume_liftqueue_1(void);
void fc_guest_resume_liftqueue_2(void);
void fc_guest_screenqueue(void);
void fc_guest_screendetach(void);
void fc_guest_screenbind(void);
void fc_guest_gridinit(void);
void fc_guest_gridtile(void);
#endif
