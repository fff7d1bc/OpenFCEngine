#ifndef FC_REWRITE_ENVSVC_H
#define FC_REWRITE_ENVSVC_H
#include <stdint.h>

void fc_guest_isleadbyte(void);
void fc_guest_matchbyte(void);
void fc_guest_expandenv(void);
void fc_guest_buildargv(void);
void fc_guest_parseargv(void);
void fc_guest_resume_parseargv_0(void);
void fc_guest_resume_parseargv_1(void);
void fc_guest_resume_parseargv_2(void);
void fc_guest_resume_parseargv_3(void);
void fc_guest_readenv(void);
void fc_guest_setcodepage(void);
void fc_guest_resolvepage(void);
void fc_guest_pagelocale(void);
void fc_guest_resume_pagelocale_0(void);
void fc_guest_resume_pagelocale_1(void);
void fc_guest_resume_pagelocale_2(void);
void fc_guest_resume_pagelocale_3(void);
void fc_guest_resume_pagelocale_4(void);
void fc_guest_resetpage(void);
void fc_guest_initpage(void);

#include <stdlib.h>

#endif
