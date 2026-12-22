#ifndef FC_REWRITE_SMALLSVC_H
#define FC_REWRITE_SMALLSVC_H
#include <stdint.h>

void fc_guest_smallopen(void);
void fc_guest_smallgrow(void);
void fc_guest_smallrelease(void);
void fc_guest_smalltrim(void);
void fc_guest_smallfind(void);
void fc_guest_smallfree(void);
void fc_guest_smallalloc(void);
void fc_guest_smalltake(void);
void fc_guest_resume_smallalloc_0(void);
void fc_guest_resume_smallalloc_1(void);
void fc_guest_resume_smallalloc_2(void);
void fc_guest_resume_smallalloc_3(void);
void fc_guest_resume_smallalloc_4(void);

#endif
