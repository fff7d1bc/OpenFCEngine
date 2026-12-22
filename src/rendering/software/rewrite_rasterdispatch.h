#ifndef FC_REWRITE_RASTERDISPATCH_H
#define FC_REWRITE_RASTERDISPATCH_H

#include <stdint.h>

void fc_guest_rasterinit(void);
void fc_guest_rasterselect(void);
void fc_guest_rastertriangle(void);
void fc_guest_resume_rastertriangle_0(void);
void fc_guest_rasterpolygon(void);
void fc_guest_resume_rasterpolygon_0(void);
void fc_guest_rasterbounds(void);

void fc_guest_rastersetup(void);
void fc_guest_resume_rastersetup_0(void);
void fc_guest_resume_rastersetup_1(void);
void fc_guest_resume_rastersetup_2(void);
void fc_guest_resume_rastersetup_3(void);
void fc_guest_resume_rastersetup_4(void);
void fc_guest_resume_rastersetup_5(void);
void fc_guest_resume_rastersetup_6(void);
void fc_guest_resume_rastersetup_7(void);
void fc_guest_resume_rastersetup_8(void);
void fc_guest_resume_rastersetup_9(void);
void fc_guest_resume_rastersetup_10(void);
void fc_guest_resume_rastersetup_11(void);
void fc_guest_resume_rastersetup_12(void);
void fc_guest_resume_rastersetup_13(void);
void fc_guest_resume_rastersetup_14(void);
void fc_guest_resume_rastersetup_15(void);
void fc_guest_resume_rastersetup_16(void);
void fc_guest_resume_rastersetup_17(void);

void fc_guest_rastermode2(void);
void fc_guest_resume_rastermode2_0(void);
void fc_guest_resume_rastermode2_1(void);
void fc_guest_resume_rastermode2_2(void);
void fc_guest_resume_rastermode2_3(void);

/* The menu holds its process clock in ESI across startup and shutdown.
   Voice setup has already matched that value to the input at 40be5d.
   Prove the same boundary, both ESI slots and the exact stack delta
   before representing them by their source in the block comparison. */
typedef struct {
    uint32_t visit,phase,tick,update,sp,value,pending;
} FcRasterClock;

static inline int fc_raster_menu_record(uint32_t *r,FcRasterClock *c) {
    if (r[2]!=0x45b1c0 || r[3]!=0x40bd00) return 1;
    if (c->pending!=1 || r[0]!=68 || !r[4] || (r[5]!=0 && r[5]!=2) || r[21] ||
        r[4]!=c->visit || r[5]!=c->phase || r[6]!=c->tick || r[7]!=c->update ||
        r[8]!=c->sp+52 || r[34]!=0x61000005 || r[64]!=0x69000002 ||
        r[35]!=c->value || r[65]!=c->value) return 0;
    c->pending=0;
    r[35]=r[65]=0x40be5d;
    return 1;
}

#endif
