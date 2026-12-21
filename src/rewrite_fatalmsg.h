#ifndef FC_REWRITE_FATALMSG_H
#define FC_REWRITE_FATALMSG_H
#include <stdint.h>

void fc_guest_paddedcopy(void);
void fc_guest_fatalruntime(void);
void fc_guest_fatalbanner(void);
void fc_guest_runtimeerror(void);
void fc_guest_formatfailure(void);
void fc_guest_fataldialog(void);

#endif
