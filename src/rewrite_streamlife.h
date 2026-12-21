#ifndef FC_REWRITE_STREAMLIFE_H
#define FC_REWRITE_STREAMLIFE_H
#include <stdint.h>

void fc_guest_streamcommit(void);
void fc_guest_streamflushall(void);
void fc_guest_streamflushlist(void);
void fc_guest_streamtable(void);
void fc_guest_streamshutdown(void);
void fc_guest_fdcommit(void);
void fc_guest_fdstartup(void);
void fc_guest_consoleformat(void);
void fc_guest_streamtemp(void);
void fc_guest_streamrestore(void);
void fc_guest_resume_streamshutdown_0(void);

#endif
