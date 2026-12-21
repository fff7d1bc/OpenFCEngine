#ifndef FC_REWRITE_READERSVC_H
#define FC_REWRITE_READERSVC_H
#include <stdint.h>

void fc_guest_readerstart(void);
void fc_guest_readerworker(void);
void fc_guest_readerstop(void);
void fc_guest_readeropen(void);
void fc_guest_readerclose(void);
void fc_guest_readersignal(void);
void fc_guest_readerlength(void);
void fc_guest_readeralloc(void);
void fc_guest_readerfree(void);
void fc_guest_readerrecycle(void);
void fc_guest_readerpump(void);
void fc_guest_readerschedule(void);
void fc_guest_readercomplete(void);

#endif
