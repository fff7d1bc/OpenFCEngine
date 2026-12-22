/* PC contact adapter. Parent and live-entry paths share their actual
 * epilogues and the slot pointer is reloaded after method 14. */
#include "native_mover.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "math/native_vector.h"
#include "rewrite_mover.h"
#include "core/abi/rewrite_kinematics_frame.h"

enum { SURFACE_MISSION=0x511f80, SURFACE_DISABLED=PC_PLAYER_OVERRIDE };
static inline uint32_t surface_policy(uint32_t mission,uint32_t slot) {
    return kin_read(mission+(slot?0x98:8),4);
}

static void finish_turn(uint32_t target) {
    uint32_t field=g_ecx+0xb0,raw=kin_read(field,2);
    /* A 16-bit read keeps the previous upper half, including the
     * negative class-three intermediate or an unset response. */
    g_edx=(g_edx&0xffff0000u)|raw;
    uint32_t delta=fc_surface_turn(target,(int16_t)raw);
    player_add(delta,g_edx);
    g_eax=g_edx+delta;
    g_esi=MEM32(g_esp);
    kin_write(field,g_eax,2);
    g_esp+=8;
}
static void choose_turn(unsigned code) {
    uint32_t target=fc_surface_target((int16_t)kin_read(g_ecx+0xb0,2),code);
    if (target==UINT32_MAX) g_edx=target;
    finish_turn(target);
}
void fc_guest_moverturn(void) {
    g_ecx=MEM32(g_esp+4);
    MEM32(g_esp-4)=g_esi;
    g_esp-=4;
    uint32_t code=kin_read(g_ecx+0xb8,1)&7;
    g_edx=code-1;
    if (g_edx<4) {
        FC_SWITCH(0x4438c4+4*g_edx);
        choose_turn(code);
    } else finish_turn(0);
}
void fc_guest_resume_moverturn_0(void) {choose_turn(1);}
void fc_guest_resume_moverturn_1(void) {choose_turn(2);}
void fc_guest_resume_moverturn_2(void) {choose_turn(3);}
void fc_guest_resume_moverturn_3(void) {choose_turn(4);}
void fc_guest_resume_moverturn_4(void) {finish_turn(g_edx);}
void fc_guest_resume_moverturn_5(void) {finish_turn(g_eax);}

static void impact_return(void) {
    g_esp=g_ebp+8;
    g_ebp=MEM32(g_ebp);
}
static void scaled_impact(unsigned policy) {
    g_esi=MEM32(g_esp);
    if (policy<3) {
        FcImpactQuotient result=fc_impact_quotient(g_ecx,policy);
        g_edx=policy==1?result.correction:result.upper;
        player_add(result.base,result.correction);
        g_ecx=result.base+result.correction;
    } else if (policy==3) player_test(g_ecx=0);
    g_eax=g_ecx;
    impact_return();
}

void fc_guest_moverimpact(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(sp-8)=g_ecx;
    uint32_t speed=MEM32(sp+8);
    if ((int32_t)speed<=0x93333) {
        player_test(g_eax=0);
        impact_return();
        return;
    }
    MEM32(sp-12)=g_esi;
    g_esp=sp-12;
    FcImpact scale=fc_impact_scale(speed);
    MEM32(sp+8)=scale.scaled;
    uint32_t curve;
    if (scale.scaled<=0x8000) curve=fc_fixed_product(0x9cc4,MEM32(sp+8));
    else if (scale.scaled<=0xc000) {
        g_eax=0;
        g_ecx=scale.numerator;
        g_edx=MEM32(sp-16)=scale.scaled;
        player_sub(g_edx,0xc000);
        kin_call(0x443944,FC_ENTRY(fc_guest_sqrt_q16),sp-20,1);
        MEM32(sp-8)=g_eax;
        uint32_t input=MEM32(sp+8),root=MEM32(sp-8);
        MEM32(sp+8)=fc_fixed_product(input,root);
        curve=fc_fixed_product(0xddb3,MEM32(sp+8));
    } else {
        uint32_t a=MEM32(sp+8),b=MEM32(sp+8);
        curve=fc_fixed_product(a,b);
    }
    g_esi=MEM32(sp+4);
    MEM32(sp+8)=curve;
    MEM32(sp+4)=(uint32_t)(int16_t)kin_read(g_esi+0x1e,2);
    uint32_t health=MEM32(sp+4),fraction=MEM32(sp+8);
    uint32_t info=kin_read(g_esi+0xac,4),slot=kin_read(info+0xc1,1);
    g_edx=kin_read(SURFACE_MISSION,4);
    g_ecx=100*fc_fixed_product(health,fraction);
    uint32_t policy=surface_policy(g_edx,slot);
    player_sub(policy,3);
    if (policy<=3) FC_SWITCH(0x443a34+4*policy);
    scaled_impact(policy);
}
void fc_guest_resume_moverimpact_0(void) {scaled_impact(2);}
void fc_guest_resume_moverimpact_1(void) {scaled_impact(1);}
void fc_guest_resume_moverimpact_2(void) {scaled_impact(0);}
void fc_guest_resume_moverimpact_3(void) {scaled_impact(3);}

static void leave_surface(uint32_t sp) {
    g_esi=MEM32(sp-24);
    g_ebx=MEM32(sp-20);
    player_add(sp-16,16);
    g_esp=sp+4;
}
static void publish_response(void) {
    uint32_t sp=g_esp+32;
    g_eax=kin_read(g_esi+0xac,4);
    g_ecx=fc_frame_low8(g_ecx,MEM8(sp-16));
    g_ebp=MEM32(sp-32);
    g_edi=MEM32(sp-28);
    kin_write(g_eax+0x147,g_ecx,1);
    leave_surface(sp);
}
static void move_surface(unsigned index) {
    FcDisplacement step=fc_surface_displacement(index);
    uint32_t p=g_esi+0x50+8*step.axis;
    kin_write(p,kin_read(p,4)+(uint32_t)step.delta,4);
    publish_response();
}

/* The four words passed to the dispatcher include a pointer to a
 * three-word packet. Its second word has an untouched padding byte. */
static void apply_surface(void) {
    uint32_t sp=g_esp+32;
    if (MEM16(sp-8)!=(uint16_t)g_edx) {
        MEM32(sp-4)=g_edx;
        MEM32(sp-36)=g_edx;
        g_edx=sp-12;
        player_add(g_edi,0u-100);
        g_edi-=100;
        MEM32(sp-40)=g_edx;
        MEM32(sp-44)=g_esi;
        MEM32(sp-48)=14;
        MEM32(sp-12)=g_edi;
        MEM8(sp-6)=(uint8_t)g_ebx;
        kin_call(0x443c98,FC_ENTRY(fc_guest_player_mech_method),sp-52,4);
    }
    publish_response();
}

static void latch_surface(void) {
    g_ecx=kin_read(g_esi+0xac,4);
    kin_write(g_ecx+0x146,g_ebx,1);
    g_eax=kin_read(g_esi+0xac,4);
    g_ebp=kin_read(SURFACE_MISSION,4);
    uint32_t slot=kin_read(g_eax+0xc1,1);
    g_ecx=fc_frame_low8(g_ecx,slot);
    g_ebx=1;
    if (!surface_policy(g_ebp,slot) && !kin_read(g_eax+0xad,1)) {
        g_ecx=(uint32_t)(int8_t)slot;
        if (!kin_read(SURFACE_DISABLED+g_ecx,1)) {
            kin_write(g_eax+0xde,1,1);
            g_eax=kin_read(g_esi+0xac,4);
            kin_write(g_eax+0x326,0,2);
            return;
        }
    }
    uint32_t form=kin_read(g_eax+0xad,1);
    g_ecx=fc_frame_low8(g_ecx,form);
    if (!form) kin_write(g_eax+0x2fd,1,1);
}

static void indexed_surface(void) {
    g_ecx=kin_read(g_esi+0xac,4);
    uint32_t slot=kin_read(g_ecx+0xc1,1);
    g_eax=fc_frame_low8(g_eax,slot);
    g_ebp=(uint32_t)(int8_t)slot;
    if (kin_read(SURFACE_DISABLED+g_ebp,1) || (g_edi==14 && slot) ||
        (g_edi==15 && slot!=1)) return;
    g_ecx=5u*(uint32_t)(int8_t)kin_read(g_ecx+0xad,1);
    int8_t amount=(int8_t)kin_read(0x48c290+(g_edi-6)+2*g_ecx,1);
    g_eax=fc_surface_amount(amount);
    MEM16(g_esp+24)=(uint16_t)g_eax;
}
static void surface_action(unsigned action) {
    switch (action) {
    case 1:latch_surface();break;
    case 2:
        g_ecx=kin_read(g_esi+0xac,4);
        g_eax=(uint32_t)(int8_t)kin_read(g_ecx+0xc1,1);
        if (!kin_read(SURFACE_DISABLED+g_eax,1)) MEM16(g_esp+24)=10000;
        break;
    case 3:MEM32(g_esp+16)=2;break;
    case 4:MEM32(g_esp+16)=g_ebx;break;
    case 5:MEM32(g_esp+16)=3;break;
    case 6:indexed_surface();break;
    }
    apply_surface();
}

void fc_guest_moverstep(void) {
    uint32_t sp=g_esp;
    MEM32(sp-20)=g_ebx;
    MEM32(sp-24)=g_esi;
    g_esi=MEM32(sp+4);
    g_ebx=1;
    g_edx=0;
    g_eax=fc_frame_low8(g_eax,kin_read(g_esi+0xb9,1));
    MEM32(sp-16)=0;
    if (g_eax&1) {
        leave_surface(sp);
        return;
    }
    MEM32(sp-28)=g_edi;
    g_edi=MEM32(sp+8);
    MEM32(sp-32)=g_ebp;
    g_esp=sp-32;
    if (g_edi-32<16) {
        g_eax=g_edi-32;
        FC_SWITCH(0x443cb8+4*g_eax);
        move_surface(g_eax);
        return;
    }
    MEM16(sp-8)=0;
    if (g_edi<16) {
        g_eax=g_edi<6?g_edi:6;
        FC_SWITCH(0x443cf8+4*g_eax);
        surface_action(g_eax);
    } else apply_surface();
}

void fc_guest_resume_moverstep_0(void) {move_surface(0);}
void fc_guest_resume_moverstep_1(void) {move_surface(1);}
void fc_guest_resume_moverstep_2(void) {move_surface(2);}
void fc_guest_resume_moverstep_3(void) {move_surface(3);}
void fc_guest_resume_moverstep_4(void) {move_surface(4);}
void fc_guest_resume_moverstep_5(void) {move_surface(5);}
void fc_guest_resume_moverstep_6(void) {move_surface(6);}
void fc_guest_resume_moverstep_7(void) {move_surface(7);}
void fc_guest_resume_moverstep_8(void) {move_surface(11);}
void fc_guest_resume_moverstep_9(void) {move_surface(10);}
void fc_guest_resume_moverstep_10(void) {move_surface(8);}
void fc_guest_resume_moverstep_11(void) {move_surface(9);}
void fc_guest_resume_moverstep_12(void) {move_surface(15);}
void fc_guest_resume_moverstep_13(void) {move_surface(14);}
void fc_guest_resume_moverstep_14(void) {move_surface(12);}
void fc_guest_resume_moverstep_15(void) {move_surface(13);}
void fc_guest_resume_moverstep_16(void) {surface_action(1);}
void fc_guest_resume_moverstep_17(void) {surface_action(2);}
void fc_guest_resume_moverstep_18(void) {surface_action(3);}
void fc_guest_resume_moverstep_19(void) {surface_action(4);}
void fc_guest_resume_moverstep_20(void) {surface_action(5);}
void fc_guest_resume_moverstep_21(void) {surface_action(6);}
void fc_guest_resume_moverstep_22(void) {apply_surface();}
void fc_guest_resume_moverstep_23(void) {publish_response();}
