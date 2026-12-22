#ifndef FC_REWRITE_POOL_H
#define FC_REWRITE_POOL_H
#include <stdint.h>

void fc_guest_poolpressure(void);
void fc_guest_arenarelease(void);
void fc_guest_arenainit(void);
void fc_guest_poolalloc(void);
void fc_guest_resume_poolalloc_0(void);
void fc_guest_resume_poolalloc_1(void);
void fc_guest_resume_poolalloc_2(void);
void fc_guest_resume_poolalloc_3(void);
void fc_guest_resume_poolalloc_4(void);
void fc_guest_resume_poolalloc_5(void);
void fc_guest_arenalow(void);
void fc_guest_arenahigh(void);
void fc_guest_poolfree(void);
void fc_guest_arenasearch(void);
void fc_guest_poolcreate(void);
void fc_guest_poolrelease(void);
void fc_guest_descriptoradd(void);
void fc_guest_descriptorhas(void);
void fc_guest_descriptorfind(void);
void fc_guest_chunkbody(void);
void fc_guest_chunkheader(void);
#endif
