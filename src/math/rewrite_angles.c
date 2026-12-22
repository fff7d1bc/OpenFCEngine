/* Preserve the PC direction helpers' argument scratch, transmitted
 * result registers, and independently addressable continuations. */
#include "native_angles.h"
#include "native_vector.h"
#include "rewrite_angles.h"
#include "core/abi/rewrite_kinematics_frame.h"

static inline uint32_t sample_wave(uint32_t index) {
    return kin_read(0x48b8c8+index*2,2);
}

static void wave_pair(unsigned quadrant,uint32_t s,uint32_t c) {
    uint32_t sp=g_esp+4,first=MEM32(sp+8);
    FcSinCos pair=fc_orient_wave(s,c,quadrant);
    kin_write(first,pair.sine,4);
    /* The sine destination can alias the other pointer. */
    uint32_t second=MEM32(sp+12);
    kin_write(second,pair.cosine,4);
    g_edx=first;
    g_eax=(quadrant&1)?pair.cosine:second;
    g_ecx=(quadrant&1)?second:pair.cosine;
    if (quadrant) player_sub(0,quadrant==1?s:c);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_sincos(void) {
    uint32_t phase=MEM32(g_esp+4)&4095,index=phase&1023,quadrant=phase>>10;
    MEM32(g_esp-4)=g_esi;
    g_esp-=4;
    uint32_t s=sample_wave(index)*2;
    uint32_t c=sample_wave(1024-index)*2;
    player_sub(quadrant,3);
    FC_SWITCH(0x438fa0+4*quadrant);
    wave_pair(quadrant,s,c);
}
void fc_guest_resume_sincos_0(void) {wave_pair(0,g_eax,g_ecx);}
void fc_guest_resume_sincos_1(void) {wave_pair(1,g_eax,g_ecx);}
void fc_guest_resume_sincos_2(void) {wave_pair(2,g_eax,g_ecx);}
void fc_guest_resume_sincos_3(void) {wave_pair(3,g_eax,g_ecx);}

void fc_guest_sine(void) {
    uint32_t phase=MEM32(g_esp+4)&4095,index=phase&1023;
    g_ecx=phase;
    g_edx=sample_wave((phase&1024)?1024-index:index);
    uint32_t magnitude=2*g_edx;
    if (phase&2048) {
        g_eax=0u-magnitude;
        player_sub(0,magnitude);
    } else {
        g_eax=magnitude;
        player_flags(FK_NARROW(FK_TEST,24),(phase>>8)<<24,8u<<24,0);
    }
    g_esp+=4;
}

static void short_return(void) {
    g_edi=MEM32(g_esp);
    g_esi=MEM32(g_esp+4);
    g_esp+=12;
}
static void short_sector(unsigned sector,uint32_t x,uint32_t y) {
    uint32_t minor=sector&4?x:y;
    FcShortRatio ratio=fc_short_ratio(minor,sector&4?y:x);
    uint32_t q=ratio.quotient;
    g_ecx=x;
    g_edx=ratio.remainder;
    switch (sector) {
    case 0:player_shift(minor<<5,(minor>>27)&1);g_eax=q;break;
    case 1:player_sub(128,q);g_eax=g_ecx=128-q;break;
    case 2:player_sub(0,q);g_eax=0u-q;break;
    case 3:player_sub(q,128);g_eax=q-128;break;
    case 4:player_sub(64,q);g_eax=g_edx=64-q;break;
    case 5:player_add(q,64);g_eax=q+64;break;
    case 6:player_sub(q,64);g_eax=q-64;break;
    default:player_sub(0u-64,q);g_eax=g_ecx=0u-64-q;break;
    }
    short_return();
}

void fc_guest_coarse(void) {
    uint32_t sp=g_esp,x=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_esp=sp-8;
    uint32_t y=MEM32(sp+8);
    if (!(x|y)) {
        g_edx=0;
        player_test(g_eax=0);
        short_return();
        return;
    }
    uint32_t a=fc_angle_magnitude(x),b=fc_angle_magnitude(y);
    MEM8(sp+4)=0;
    if (x>>31) MEM8(sp+4)=1;
    if (y>>31) MEM8(sp+4)|=2;
    if (fc_steeper(a,b)) MEM8(sp+4)|=4;
    uint32_t sector=MEM32(sp+4)&255;
    FC_SWITCH(0x4390d8+4*sector);
    short_sector(sector,a,b);
}
/* This table is laid out in decreasing octant order. */
void fc_guest_resume_coarse_0(void) {short_sector(7,g_ecx,g_esi);}
void fc_guest_resume_coarse_1(void) {short_sector(6,g_ecx,g_esi);}
void fc_guest_resume_coarse_2(void) {short_sector(5,g_ecx,g_esi);}
void fc_guest_resume_coarse_3(void) {short_sector(4,g_ecx,g_esi);}
void fc_guest_resume_coarse_4(void) {short_sector(3,g_ecx,g_esi);}
void fc_guest_resume_coarse_5(void) {short_sector(2,g_ecx,g_esi);}
void fc_guest_resume_coarse_6(void) {short_sector(1,g_ecx,g_esi);}
void fc_guest_resume_coarse_7(void) {short_sector(0,g_ecx,g_esi);}

static void heading_return(void) {
    g_edi=MEM32(g_esp);
    g_esi=MEM32(g_esp+4);
    g_ebp=MEM32(g_esp+8);
    g_esp+=16;
}
static void fine_sector(unsigned sector,uint32_t offset) {
    g_eax=fc_bearing_sector(sector,offset);
    switch (sector) {
    case 1:player_sub(0x400000,offset);break;
    case 2:player_sub(0x800000,offset);break;
    case 4:player_sub(0,offset);break;
    case 7:player_sub(0xffc00000,offset);break;
    }
    heading_return();
}
static void interpolate_heading(uint32_t ratio,unsigned sector) {
    uint32_t base=0x48c110+4*fc_shift_signed(ratio,12);
    /* Signed indices may cross into the tail of the wave table.
     * The last addition reads the base knot again. */
    MEM32(g_ebp+12)=ratio&4095;
    uint32_t next=kin_read(base+4,4);
    uint32_t first=kin_read(base,4);
    MEM32(g_ebp+8)=16*(next-first)+8;
    uint32_t fraction=MEM32(g_ebp+12),slope=MEM32(g_ebp+8);
    g_edx=fc_bearing_high(slope,fraction);
    uint32_t offset=fc_fixed_product(slope,fraction);
    g_ecx=fc_shift_signed(offset+kin_read(base,4),8);
    player_sub(sector,7);
    if (sector>7) {
        player_test(g_eax=0);
        heading_return();
        return;
    }
    FC_SWITCH(0x4393a8+4*sector);
    fine_sector(sector,g_ecx);
}
void fc_guest_heading(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    uint32_t x=MEM32(sp+4);
    MEM32(sp-8)=g_esi;
    uint32_t y=MEM32(sp+8);
    MEM32(sp-12)=g_edi;
    g_esp=sp-12;
    if (!(x|y)) {
        g_ecx=0;
        player_test(g_eax=0);
        heading_return();
        return;
    }
    FcBearingRatio r=fc_bearing_ratio(x,y);
    uint32_t a=fc_angle_magnitude(x),b=fc_angle_magnitude(y);
    MEM32(sp+4)=a;
    MEM32(sp+8)=b;
    /* The reciprocal generally takes the first argument slot. A
     * positive numerator in the swapped case keeps that slot. */
    int swap=r.sector&1;
    int positive=(int32_t)(swap?a:b)>0;
    uint32_t left,right;
    if (swap && positive) {
        MEM32(sp+8)=r.reciprocal;
        left=MEM32(sp+4);
        right=MEM32(sp+8);
    } else {
        if (!positive) MEM32(sp+8)=r.numerator;
        MEM32(sp+4)=r.reciprocal;
        left=MEM32(sp+8);
        right=MEM32(sp+4);
    }
    uint32_t ratio=fc_fixed_product(left,right);
    interpolate_heading(r.inverted?0u-ratio:ratio,r.sector);
}
void fc_guest_resume_heading_0(void) {interpolate_heading(g_eax,g_edi);}
void fc_guest_resume_heading_1(void) {fine_sector(0,g_ecx);}
void fc_guest_resume_heading_2(void) {fine_sector(1,g_ecx);}
void fc_guest_resume_heading_3(void) {fine_sector(2,g_ecx);}
void fc_guest_resume_heading_4(void) {fine_sector(3,g_ecx);}
void fc_guest_resume_heading_5(void) {fine_sector(4,g_ecx);}
void fc_guest_resume_heading_6(void) {fine_sector(5,g_ecx);}
void fc_guest_resume_heading_7(void) {fine_sector(6,g_ecx);}
void fc_guest_resume_heading_8(void) {fine_sector(7,g_ecx);}
