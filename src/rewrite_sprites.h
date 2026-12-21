#ifndef FC_REWRITE_SPRITES_H
#define FC_REWRITE_SPRITES_H
#include <stdint.h>

void fc_guest_pyrupload(void);
void fc_guest_pyrregister(void);
void fc_guest_pyrpublish(void);
void fc_guest_spriteowner(void);
void fc_guest_spritecolorrates(void);
void fc_guest_spritemethod(void);
void fc_guest_spriteinit(void);
void fc_guest_spriteupdate(void);
void fc_guest_spriteinterpolate(void);
void fc_guest_spriteunlink(void);
void fc_guest_spriteinsert(void);
void fc_guest_resume_spriteinsert_0(void);
void fc_guest_spritecreate(void);
void fc_guest_spritecollect(void);
void fc_guest_spriteregister(void);
void fc_guest_load_permanent_sprite(void);
void fc_guest_spritegrid(void);
void fc_guest_spritedraw(void);
void fc_guest_resume_spritedraw_0(void);
void fc_guest_resume_spritedraw_1(void);
void fc_guest_resume_spritedraw_2(void);
void fc_guest_resume_spritedraw_3(void);
void fc_guest_resume_spritedraw_4(void);
void fc_guest_spritefront(void);
void fc_guest_fragupdate(void);
void fc_guest_fragcleanup(void);
void fc_guest_fragexpire(void);
void fc_guest_fragremove(void);
void fc_guest_fragdraw(void);

#endif
