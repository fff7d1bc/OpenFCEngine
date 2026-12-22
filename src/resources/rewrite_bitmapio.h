#ifndef FC_REWRITE_BITMAPIO_H
#define FC_REWRITE_BITMAPIO_H
#include <stdint.h>

void fc_guest_bitmapsurface(void);
void fc_guest_bitmapload(void);
void fc_guest_bitmapdecode(void);
void fc_guest_bitmaprow(void);
void fc_guest_bitmaprelease(void);
void fc_guest_bitmapfreelist(void);
void fc_guest_bitmaploadlist(void);
void fc_guest_bitmapblit(void);
void fc_guest_resume_bitmapdecode_0(void);

#endif
