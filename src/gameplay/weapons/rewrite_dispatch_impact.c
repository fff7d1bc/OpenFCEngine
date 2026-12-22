/* Actor endpoint selection and visual effect requests. Chain and free
 * endpoints use the same local coordinates, with separate live joins. */
#include "native_dispatchsvc.h"
#include "rewrite_dispatch_layout.h"
#include "rewrite_dispatchsvc_frame.h"

/* Two angles consume exactly two primary draws. The second cosine
   occupies the old target argument on the stack. */
static void impact_offsets(uint32_t f) {
    uint32_t p=g_ebp;
    MEM8(p-13)=1;
    dispatchsvc_call(0x44e1ce,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    g_edx=p-4;
    g_ecx=p-8;
    fc_frame_test32(g_eax,4095);
    g_eax&=4095;
    DISPATCHSVC_INVOKE(f,0x44e1e1,FC_ENTRY(fc_guest_sincos),g_eax,g_ecx,g_edx);
    dispatchsvc_call(0x44e1e9,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    g_edx=p+20;
    g_ecx=p-12;
    fc_frame_test32(g_eax,4095);
    g_eax&=4095;
    DISPATCHSVC_INVOKE(f,0x44e1fc,FC_ENTRY(fc_guest_sincos),g_eax,g_ecx,g_edx);

    FcShotScatter scatter=fc_action_scatter(MEM32(p-32),MEM32(p-8),MEM32(p-4),
                                              MEM32(p-12),MEM32(p+20));
    MEM32(p-8)=scatter.sine;
    MEM32(p-4)=scatter.cosine;
    MEM32(p+20)=scatter.plane;
    MEM32(p-28)=scatter.x;
    MEM32(p-60)=scatter.side;
    MEM32(p-24)=scatter.y;
    MEM32(p-20)=scatter.z;
}

/* Clamp a distant endpoint to the authored length. A shorter one
   uses the side of the target facing the origin. */
static void impact_endpoint(uint32_t f) {
    uint32_t p=g_ebp,origin=MEM32(p+16);
    uint32_t tx=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER);
    uint32_t ty=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER+4);
    uint32_t dx=dispatchsvc_word(origin)-tx;
    uint32_t dy=dispatchsvc_word(origin+4)-ty;
    uint32_t dz=dispatchsvc_word(origin+8);
    dz-=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
    MEM32(p-44)=dx;
    MEM32(p-40)=dy;
    MEM32(p-36)=dz;
    g_eax=fc_fixed_product(dx,dx)+fc_fixed_product(dy,dy)+fc_fixed_product(dz,dz);
    uint32_t definition=dispatchsvc_word(MEM32(p+8));
    g_ebx=dispatchsvc_i16(definition+PC_SHOT_REACH);
    FcShotReach reach=fc_action_reach(g_eax,(int16_t)g_ebx);
    g_ecx=reach.limit;
    g_edx=reach.distance;
    player_sub(g_edx,g_ecx);
    if (reach.clamp) {
        DISPATCHSVC_INVOKE(f,0x44e2e7,FC_ENTRY(fc_guest_inverse),g_eax);
        MEM32(p-60)=g_eax;
        uint32_t scale=fc_fixed_product(g_eax,g_ebx<<4);
        MEM32(p-32)=scale;
        g_ebx=MEM32(p+16);
        MEM32(p-28)=dispatchsvc_word(g_ebx)-fc_fixed_product(scale,MEM32(p-44));
        g_edx=dispatchsvc_word(g_ebx+4)-fc_fixed_product(scale,MEM32(p-40));
        MEM32(p-24)=g_edx;
        g_eax=fc_fixed_product(scale,MEM32(p-36));
        g_ecx=dispatchsvc_word(g_ebx+8)-g_eax;
        MEM32(p-20)=g_ecx;
        player_test(g_esi=0);
        return;
    }
    g_edx=p-28;
    g_eax=p-44;
    MEM8(p-13)=1;
    DISPATCHSVC_INVOKE(f,0x44e368,FC_ENTRY(fc_guest_dot),g_eax,g_edx);
    uint32_t cx=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER);
    uint32_t cy=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER+4);
    uint32_t cz=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
    if (fc_action_reverse(g_eax)) {
        MEM32(p-28)=cx-MEM32(p-28);
        MEM32(p-24)=cy-MEM32(p-24);
        player_sub(cz,MEM32(p-20));
        g_eax=cz-MEM32(p-20);
        MEM32(p-20)=g_eax;
    } else {
        MEM32(p-28)+=cx;
        MEM32(p-24)+=cy;
        player_add(MEM32(p-20),cz);
        MEM32(p-20)+=cz;
        g_eax=cz;
    }
}

static void impact_select(uint32_t f) {
    uint32_t p=g_ebp;
    g_eax=dispatchsvc_word(MEM32(p+8));
    g_edi=0;
    MEM8(p-13)=0;
    if (dispatchsvc_byte(g_eax+PC_FIRE_ACTION)==FC_ACTION_STRAND) {
        g_ecx=fc_frame_low8(g_ecx,dispatchsvc_byte(g_eax+PC_SHOT_SOURCE_EFFECT));
        if ((uint8_t)g_ecx) {
            g_ecx&=255;
            g_edi=dispatchsvc_word(pc_shot_effect(0,g_ecx));
            if (g_edi && dispatchsvc_byte(g_edi+PC_FX_DEF_KIND)!=FC_STRAND_EFFECT) g_edi=0;
        }
    }
    if (g_edi) {
        g_ecx=fc_frame_low8(g_ecx,dispatchsvc_byte(g_edi+PC_FX_DEF_SUCCESSOR));
        MEM8(p-64)=(uint8_t)g_ecx;
    } else {
        g_edx=fc_frame_low8(g_edx,dispatchsvc_byte(g_eax+PC_SHOT_SOURCE_EFFECT));
        MEM8(p-64)=(uint8_t)g_edx;
    }
    g_esi=MEM32(p+20);
    FcShotTarget target={.targeted=g_esi!=0,.custom=g_edi!=0};
    if (target.targeted && target.custom) {
        g_ecx=fc_frame_low8(g_ecx,dispatchsvc_byte(g_edi+PC_STRAND_DEF_SOCKET));
        target.socket=(uint8_t)g_ecx;
    }
    enum FcShotEndpoint endpoint=fc_action_endpoint(FC_SHOT_BY_ACTOR,target);
    if (endpoint==FC_ENDPOINT_FORWARD) {
        uint32_t actor=MEM32(p+12);
        uint32_t length=dispatchsvc_i16(g_eax+PC_SHOT_REACH);
        uint32_t x=dispatchsvc_word(actor+PC_MOTION_DIRECTION);
        uint32_t y=dispatchsvc_word(actor+PC_MOTION_DIRECTION+4);
        uint32_t from=MEM32(p+16);
        MEM32(p-28)=fc_action_forward(x,length)+dispatchsvc_word(from);
        length=dispatchsvc_i16(g_eax+PC_SHOT_REACH);
        MEM32(p-24)=fc_action_forward(y,length)+dispatchsvc_word(from+4);
        length=dispatchsvc_i16(g_eax+PC_SHOT_REACH);
        uint32_t z=fc_action_forward(dispatchsvc_word(actor+PC_MOTION_DIRECTION+8),length);
        g_eax=dispatchsvc_word(from+8);
        player_add(z,g_eax);
        MEM32(p-20)=z+g_eax;
        return;
    }
    if (endpoint==FC_ENDPOINT_SOCKET) {
        fc_frame_cmp8(g_ecx,FC_STRAND_LAST_SOCKET);
        g_ecx=target.socket;
        g_eax=p-28;
        g_edx=g_esi+PC_ACTOR_MODEL;
        DISPATCHSVC_INVOKE(f,0x44e176,FC_ENTRY(fc_guest_frame_socket),g_edx,g_ecx,g_eax);
        return;
    }
    g_eax=fc_frame_low16(g_eax,dispatchsvc_half(g_eax+PC_SHOT_SPREAD));
    fc_frame_test_value16(g_eax);
    enum FcScatterScale scale=fc_action_spread((int16_t)g_eax,target.custom);
    if (scale==FC_SCATTER_WEAPON) {
        uint32_t radius=(int16_t)g_eax;
        MEM32(p-32)=radius;
        if (g_edi) g_edx=radius;
        else g_ecx=radius;
    } else if (scale==FC_SCATTER_EFFECT) {
        g_eax=fc_frame_low16(g_eax,dispatchsvc_half(g_edi+PC_STRAND_DEF_RADIUS));
        FcEffectRadius effect=fc_action_effect_radius((int16_t)g_eax);
        if (effect.use_target) {
            FcHalfRadius half=fc_action_half_radius(dispatchsvc_i16(g_esi+PC_SHOT_TARGET_RADIUS));
            player_shift(half.radius,half.carry);
            g_ecx=MEM32(p-32)=half.radius;
        } else {
            g_eax=effect.radius;
            player_shift(g_eax,0);
            MEM32(p-32)=g_eax;
        }
    } else {
        FcHalfRadius half=fc_action_half_radius(dispatchsvc_i16(g_esi+PC_SHOT_TARGET_RADIUS));
        player_shift(half.radius,half.carry);
        g_eax=MEM32(p-32)=half.radius;
    }
    impact_offsets(f);
    impact_endpoint(f);
}

static void impact_probe(uint32_t f) {
    uint32_t p=g_ebp;
    g_ecx=p-56;
    g_edx=p-28;
    DISPATCHSVC_INVOKE(f,0x44e415,FC_ENTRY(fc_guest_gridwalk),g_ebx,g_edx,g_ecx,0,1);
    player_test(g_eax);
    if (g_eax) {
        g_eax=MEM32(p-56);
        g_ecx=MEM32(p-52);
        g_edx=MEM32(p-48);
        MEM32(p-28)=g_eax;
        MEM32(p-24)=g_ecx;
        MEM32(p-20)=g_edx;
        MEM8(p-13)=1;
        return;
    }
    player_test(g_esi);
    if (g_esi) {
        MEM8(p-146)=MEM8(p+24);
        uint32_t descriptor=dispatchsvc_word(MEM32(p+8));
        player_test(0);
        MEM16(p-148)=dispatchsvc_half(descriptor+PC_SHOT_AMOUNT);
        g_edx=p-152;
        g_eax=MEM32(p+12);
        g_ecx=dispatchsvc_half(g_eax+PC_ACTOR_NUMBER);
        MEM32(p-152)=g_ecx;
        MEM32(p-144)=g_eax;
        MEM32(f-4)=0;
        MEM32(f-8)=g_edx;
        MEM32(f-12)=g_esi;
        MEM32(f-16)=14;
        dispatchsvc_callback(0x44e477,g_esi+PC_ACTOR_METHOD,f-20,4);
    }
}

/* The descriptor supplies ordered halfword and byte writes into two
   wider argument registers. Preserve their current upper bits. */
static void impact_custom(uint32_t f) {
    g_edx=g_ebp-28;
    DISPATCHSVC_INVOKE(f,0x44e4bc,FC_ENTRY(fc_guest_endpointfixed),g_edx,0,g_eax,0);
    dispatchsvc_effect_fields(f);
    MEM32(f-52)=g_eax;
    MEM32(f-56)=g_ebx;
}

static void impact_finish(uint32_t f) {
    uint32_t p=g_ebp;
    g_eax=fc_frame_low8(g_eax,MEM8(p-13));
    g_ebx=768;
    fc_frame_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) {
        g_ecx=MEM32(p-24);
        g_edx=MEM32(p-20);
        MEM32(p-124)=MEM32(p-28);
        g_eax=dispatchsvc_word(g_esi);
        MEM32(p-120)=g_ecx;
        MEM32(p-116)=g_edx;
        MEM8(p-67)=4;
        MEM32(p-140)=g_ebx;
        g_eax=fc_frame_low8(g_eax,dispatchsvc_byte(g_eax+PC_SHOT_POINT_EFFECT));
        fc_frame_test8(g_eax,g_eax);
        if ((uint8_t)g_eax) {
            g_ecx=p-140;
            DISPATCHSVC_INVOKE(f,0x44e586,FC_ENTRY(fc_guest_effectrequest),0,g_eax,g_ecx,0,0);
        }
    }
    g_eax=fc_frame_low8(g_eax,MEM8(p-64));
    fc_frame_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) {
        g_edx=MEM32(p+12);
        g_eax=p-124;
        g_ecx=dispatchsvc_i8(g_esi+PC_CADENCE_SOCKET);
        g_edi=g_edx+PC_ACTOR_MODEL;
        DISPATCHSVC_INVOKE(f,0x44e5a5,FC_ENTRY(fc_guest_frame_socket),g_edi,g_ecx,g_eax);
        g_eax=MEM32(p-64);
        g_edx=p-140;
        MEM32(p-140)=g_ebx;
        MEM32(p-72)=g_edi;
        MEM8(p-68)=0;
        MEM8(p-67)=101;
        DISPATCHSVC_INVOKE(f,0x44e5cf,FC_ENTRY(fc_guest_effectrequest),0,g_eax,g_edx,0,0);
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_esp=p+8;
    g_ebp=MEM32(p);
}

enum ImpactStage { IMPACT_SELECT, IMPACT_ORIGIN, IMPACT_CHECK, IMPACT_EFFECT, IMPACT_CUSTOM, IMPACT_BUILD };

static void impact_run(uint32_t f,enum ImpactStage stage) {
    switch (stage) {
    case IMPACT_SELECT:
        impact_select(f);
        /* fall through */
    case IMPACT_ORIGIN:
        g_ebx=MEM32(g_ebp+16);
        /* fall through */
    case IMPACT_CHECK:
        impact_probe(f);
        /* fall through */
    case IMPACT_EFFECT:
        g_esi=MEM32(g_ebp+8);
        g_eax=dispatchsvc_word(g_esi);
        if (dispatchsvc_byte(g_eax+PC_FIRE_ACTION)!=FC_ACTION_STRAND) break;
        player_test(g_edi);
        if (!g_edi) {
            DISPATCHSVC_INVOKE(f,0x44e4fd,FC_ENTRY(fc_guest_endpointfixed),g_ebx,0,24,0);
            g_edi=g_eax;
            g_edx=g_ebp-28;
            DISPATCHSVC_INVOKE(f,0x44e511,FC_ENTRY(fc_guest_endpointfixed),g_edx,0,16,0);
            DISPATCHSVC_INVOKE(f,0x44e53f,FC_ENTRY(fc_guest_strandbuild),g_edi,g_eax,32,1,127,127,255,
                               682,0x4000,0xffffd000,0,0,0,1);
            break;
        }
        g_ecx=fc_frame_low16(g_ecx,dispatchsvc_half(g_edi+PC_STRAND_DEF_WIDTH));
        DISPATCHSVC_INVOKE(f,0x44e49a,FC_ENTRY(fc_guest_endpointfixed),g_ebx,0,g_ecx,0);
        g_ebx=g_eax;
        g_eax=fc_frame_low8(g_eax,dispatchsvc_byte(g_edi+PC_STRAND_DEF_FLAGS));
        if (g_eax&FC_STRAND_ZERO_END_WIDTH) player_test(g_eax=0);
        else {
            fc_frame_test8(g_eax,FC_STRAND_ZERO_END_WIDTH);
            g_eax=dispatchsvc_i16(g_edi+PC_STRAND_DEF_WIDTH);
        }
        /* fall through */
    case IMPACT_CUSTOM:
        impact_custom(f);
        /* fall through */
    case IMPACT_BUILD:
        dispatchsvc_call(0x44e53f,FC_ENTRY(fc_guest_strandbuild),f-60,14);
        break;
    }
    impact_finish(f);
}

void fc_guest_impactdispatch(void) {
    uint32_t f=g_esp-168;
    MEM32(g_esp-4)=g_ebp;
    g_ebp=g_esp-4;
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    impact_run(f,IMPACT_SELECT);
}

void fc_guest_resume_impactdispatch_0(void) { impact_run(g_esp,IMPACT_ORIGIN); }
void fc_guest_resume_impactdispatch_1(void) { impact_run(g_esp,IMPACT_CHECK); }
void fc_guest_resume_impactdispatch_2(void) { impact_run(g_esp,IMPACT_EFFECT); }
void fc_guest_resume_impactdispatch_3(void) { impact_run(g_esp,IMPACT_CUSTOM); }
void fc_guest_resume_impactdispatch_4(void) { impact_run(g_esp+56,IMPACT_BUILD); }
