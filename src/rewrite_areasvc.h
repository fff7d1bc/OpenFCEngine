#ifndef FC_REWRITE_AREASVC_H
#define FC_REWRITE_AREASVC_H
#include <stdint.h>

void fc_guest_pointrequest(void);
void fc_guest_pointcallback(void);
void fc_guest_resume_pointcallback_0(void);
void fc_guest_resume_pointcallback_1(void);
void fc_guest_resume_pointcallback_2(void);
void fc_guest_resume_pointcallback_3(void);
void fc_guest_resume_pointcallback_4(void);
void fc_guest_pointstep(void);
void fc_guest_pointcontact(void);
void fc_guest_pointfind(void);
void fc_guest_chaincallback(void);
void fc_guest_chainstep(void);
void fc_guest_resume_chainstep_0(void);
void fc_guest_resume_chainstep_1(void);
void fc_guest_resume_chainstep_2(void);
void fc_guest_resume_chainstep_3(void);
void fc_guest_resume_chainstep_4(void);
void fc_guest_chainimpact(void);
void fc_guest_chaintarget(void);
void fc_guest_areatick(void);
void fc_guest_areadelayed(void);
void fc_guest_pointsweep(void);
void fc_guest_chainsweep(void);
void fc_guest_pulsestep(void);
void fc_guest_resume_pulsestep_0(void);
void fc_guest_resume_pulsestep_1(void);
void fc_guest_resume_pulsestep_2(void);
void fc_guest_resume_pulsestep_3(void);
void fc_guest_areadraw(void);
void fc_guest_areaflash(void);
void fc_guest_areareset(void);
void fc_guest_areasound(void);

#endif
