/* Cdecl bridge for two distinct PC color systems. All scratch words,
 * original storage widths and the nested glow call remain visible. */
#include "native_effects.h"
#include "rewrite_effects.h"
#include "core/abi/rewrite_transfer.h"

static uint32_t effect_read(uint32_t p,unsigned width) {
    uint32_t v=width==4?MEM32(p):width==2?MEM16(p):MEM8(p);
    return v;
}

static void effect_write(uint32_t p,unsigned width,uint32_t v) {
    if (width==4) MEM32(p)=v;
    else if (width==2) MEM16(p)=v=(uint16_t)v;
    else MEM8(p)=v=(uint8_t)v;
}

static const FcEffectFields effects={effect_read,effect_write};

static inline void narrow_compare(uint32_t a,uint32_t b,unsigned shift) {
    a<<=shift;
    b<<=shift;
    player_flags(FK_NARROW(FK_CMP,shift),a,b,a<b);
}

static inline void narrow_add(uint32_t a,uint32_t b,unsigned shift) {
    a<<=shift;
    b<<=shift;
    player_flags(FK_NARROW(FK_ADD,shift),a,b,a+b<a);
}

static const unsigned start_rgb[]={0x6c,0x6d,0x6e,0x72,0x73,0x74};
static const unsigned live_rgb[]={0x79,0x7a,0x7b,0x7d,0x7e,0x7f};

void fc_guest_glow_initialize(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    uint32_t p=MEM32(sp+4);
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    uint8_t prefetched=0;
    for (unsigned bank=0;bank<2;bank++) {
        uint16_t period=effect_read(p+0x68+bank*2,2);
        g_eax=fc_frame_low16(g_eax,period);
        for (unsigned i=bank*3;i<bank*3+3;i++) {
            uint32_t rate=0;
            if (fc_valid_period(period)) {
                uint32_t a=p+start_rgb[i];
                /* Two early fetches in the original ramp layout. */
                int start,end;
                if (!i) {
                    end=effect_read(a+3,1);
                    start=effect_read(a,1);
                } else {
                    start=i==5 ? prefetched : effect_read(a,1);
                    end=effect_read(a+3,1);
                }
                FcEffectSlope slope=fc_effect_slope(end-start,period);
                rate=g_eax=slope.rate;
                g_edx=slope.remainder;
                if (i==4) prefetched=effect_read(p+start_rgb[5],1);
            }
            effect_write(p+0x80+2*i,2,rate);
        }
    }

    /* Copy the authored start colors before sorting the bounds. Three
     * scratch bytes alias saved ECX and the caller's argument. */
    uint8_t color[6];
    color[3]=effect_read(p+0x72,1);
    color[2]=effect_read(p+0x6e,1);
    color[1]=effect_read(p+0x6d,1);
    uint16_t rate=effect_read(p+0x80,2);
    MEM8(sp-2)=color[3];
    effect_write(p+live_rgb[3],1,color[3]);
    color[4]=effect_read(p+0x73,1);
    effect_write(p+live_rgb[2],1,color[2]);
    color[0]=effect_read(p+0x6c,1);
    MEM8(sp-1)=color[4];
    effect_write(p+live_rgb[4],1,color[4]);
    color[5]=effect_read(p+0x74,1);
    effect_write(p+live_rgb[1],1,color[1]);
    effect_write(p+live_rgb[0],1,color[0]);
    MEM8(sp+4)=color[5];
    effect_write(p+live_rgb[5],1,color[5]);

    g_eax=fc_frame_low8(g_eax,color[0]);
    g_edx=fc_frame_low8(g_edx,color[1]);
    for (unsigned i=0;i<6;i++) {
        if (i) rate=effect_read(p+0x80+2*i,2);
        if (!(rate&0x8000)) continue;
        uint32_t addr=p+start_rgb[i];
        uint8_t end=effect_read(addr+3,1);
        if (i) g_eax=fc_frame_low8(g_eax,end);
        if (i==2) color[i]=effect_read(addr,1);
        if (i==3 || i==4) color[i]=MEM8(sp+i-5);
        if (i>=2 && i<=4) g_edx=fc_frame_low8(g_edx,color[i]);
        effect_write(addr+3,1,color[i]);
        effect_write(addr,1,end);
        if (!i) color[5]=MEM8(sp+4);
    }
    narrow_compare(rate,0,16);
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_glow_rgb(void) {
    uint32_t sp=g_esp,p=MEM32(sp+4),ticks=0;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    g_ecx=p;
    uint32_t running=g_esi;
    for (unsigned i=0;i<6;i++) {
        uint32_t rate=p+0x80+2*i;
        running=fc_frame_low16(running,effect_read(rate,2));
        if (!i) {
            MEM32(sp-16)=g_edi;
            ticks=MEM32(sp+8);
        }
        FcGlowStep move=fc_glow_step((uint16_t)running,ticks);
        g_eax=move.negative_product;
        g_edx=move.amount;
        player_test(move.amount);
        if (!move.amount) continue;
        int up=!(move.amount>>31);
        uint32_t current=p+live_rgb[i],bound=p+start_rgb[i]+(up?3:0);
        uint8_t old,limit;
        int limit_first=i<4 || (i==4 && up);
        if (limit_first) {
            limit=effect_read(bound,1);
            old=effect_read(current,1);
        } else {
            old=effect_read(current,1);
            limit=effect_read(bound,1);
        }
        uint32_t scratch=sp+(i==5 || (i==4 && up) ? 8 : 4);
        MEM8(scratch)=limit;
        if (limit_first) limit=(uint8_t)MEM32(scratch);
        FcColorChange change=fc_change_color(old,move.amount,limit);
        if (change.reached) {
            if (up) g_eax=effect_read(p+0x8c,1);
            limit=MEM8(scratch);
            effect_write(current,1,limit);
            if (!up) g_eax=effect_read(p+0x8c,1);
            else g_edx=fc_frame_low8(move.amount,limit);
            fc_frame_test8(g_eax,1);
            if (g_eax&1) {
                /* The direction is stored in a short. The flag operands
                 * still see the entire temporary across reversals. */
                player_sub(0,running);
                running=0u-running;
                effect_write(rate,2,running);
            }
        } else {
            g_eax=old;
            g_edx=fc_frame_low8(move.amount,change.sum);
            narrow_add(move.amount,old,24);
            effect_write(current,1,change.sum);
        }
        if (i==4 && !up) ticks=MEM32(sp+8);
    }
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_glow_update(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=MEM32(sp+8);
    MEM32(sp-8)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-12)=g_edi;
    g_edi=g_ebp*16;
    if (g_esi) {
        MEM32(sp-16)=g_ebx;
        g_ebx=fc_frame_low8(g_ebx,8);
        do {
            if (!(effect_read(g_esi+15,1)&8)) {
                FcGlowMovement move=fc_move_glow(&effects,g_esi,g_edi);
                g_eax=move.dy;
                g_ecx=move.dz;
                g_edx=move.growth;
                narrow_add(move.old_radius,move.growth,16);
                MEM32(sp-20)=g_ebp;
                MEM32(sp-24)=g_esi;
                g_esp=sp-24;
                uint32_t parent=g_cur_func;
                MEM32(sp-28)=RECOMP_RETADDR;
                g_esp=sp-28;
                FC_ENTRY(fc_guest_glow_rgb)();
                g_cur_func=parent;
                g_esp+=8;
            }
            g_esi=effect_read(g_esi,4);
        } while (g_esi);
        g_ebx=MEM32(sp-16);
    }
    player_test(0);
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_particle_budget(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    FcFade fade=fc_fade_point(&effects,g_ecx,MEM32(sp+8));
    if (!fade.before) fc_frame_test8(0,0);
    else {
        g_eax=fade.budget;
        g_edx=fade.lane ? fc_frame_low8(g_edx,fade.after) : fade.before;
        if (fade.exhausted) narrow_compare(fade.before,fade.budget,24);
        else player_sub(fade.budget,fade.before);
    }
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_particle_rgb(void) {
    uint32_t sp=g_esp;
    uint32_t delta=MEM32(sp+12);
    uint32_t point=MEM32(sp+8);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    uint32_t owner=MEM32(sp+4);
    MEM32(sp-12)=g_edi;
    g_eax=point;
    for (unsigned lane=0;lane<3;lane++) {
        if (lane) delta=MEM32(sp+12+lane*4);
        if (!delta) {
            g_ecx=0;
            player_test(0);
            continue;
        }
        uint32_t addr=point+0x15+lane;
        uint8_t old=effect_read(addr,1);
        uint8_t limit=effect_read(owner+(delta>>31 ? 0x8f : 0x92)+lane,1);
        FcColorChange change=fc_change_color(old,delta,limit);
        g_edx=limit;
        g_ecx=change.sum;
        effect_write(addr,1,change.reached ? limit : change.sum);
        if (change.reached) {
            int reverse=effect_read(owner+0x8c,1)&2;
            uint8_t status=effect_read(point+0x14,1);
            status=fc_particle_limit(status,lane,reverse);
            effect_write(point+0x14,1,status);
            g_ecx=fc_frame_low8(g_ecx,status);
            fc_frame_test8(status,status);
        } else player_sub(change.sum,limit);
    }
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

static void particle_bounds(uint32_t owner) {
    /* The usual threshold is zero. Entering the shared suffix directly
     * uses the signed short already in the caller's frame. */
    uint16_t threshold=g_edi,rate=0;
    for (unsigned i=0;i<3;i++) {
        rate=effect_read(owner+0x96+2*i,2);
        if ((rate^32768u)<(threshold^32768u)) {
            uint8_t end=effect_read(owner+0x92+i,1);
            uint8_t start=effect_read(owner+0x8f+i,1);
            effect_write(owner+0x92+i,1,start);
            effect_write(owner+0x8f+i,1,end);
            g_eax=fc_frame_low8(g_eax,end);
            g_edx=fc_frame_low8(g_edx,start);
        }
    }
    narrow_compare(rate,threshold,16);
    g_edi=MEM32(g_esp);
    g_esi=MEM32(g_esp+4);
    g_esp+=12;
}

void fc_guest_resume_particle_bounds(void) {
    effect_write(g_ecx+0x9a,2,g_eax);
    particle_bounds(g_ecx);
}

void fc_guest_particle_initialize(void) {
    uint32_t sp=g_esp;
    uint32_t owner=g_ecx=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_esp=sp-8;
    g_edi=0;
    int serial=effect_read(owner+0x8c,1)&1;
    uint16_t period=effect_read(owner+0xa6,2);
    if (!fc_valid_period(period)) {
        if (!serial) g_eax=fc_frame_low16(g_eax,period);
        for (unsigned i=0;i<3;i++) effect_write(owner+0x96+2*i,2,0);
        particle_bounds(owner);
        return;
    }
    int total=0;
    if (serial) {
        for (unsigned i=0;i<3;i++) total+=effect_read(owner+0x8f+i,1);
    }
    for (unsigned i=0;i<3;i++) {
        if (!serial) {
            int start=effect_read(owner+0x8f+i,1);
            total=(int)effect_read(owner+0x92+i,1)-start;
        }
        FcEffectSlope slope=fc_effect_slope(total,period);
        g_eax=slope.rate;
        g_edx=slope.remainder;
        if (i<2) effect_write(owner+0x96+2*i,2,g_eax);
    }
    fc_guest_resume_particle_bounds();
}
