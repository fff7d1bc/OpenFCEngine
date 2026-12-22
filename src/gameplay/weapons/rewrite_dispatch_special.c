/* Player actions derive an origin from the alternating model socket,
   then resolve a target, a world contact and the requested visuals. */
#include "native_dispatchsvc.h"
#include "rewrite_dispatch_layout.h"
#include "rewrite_dispatchsvc_frame.h"

static void special_offsets(uint32_t f) {
    uint32_t p=g_ebp;
    MEM8(p+12)=1;
    dispatchsvc_call(0x45975c,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    g_ecx=p-28;
    g_edx=p-32;
    fc_frame_test32(g_eax,4095);
    g_eax&=4095;
    DISPATCHSVC_INVOKE(f,0x45976f,FC_ENTRY(fc_guest_sincos),g_eax,g_edx,g_ecx);
    dispatchsvc_call(0x459777,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    g_ecx=p-24;
    g_edx=p-36;
    fc_frame_test32(g_eax,4095);
    g_eax&=4095;
    DISPATCHSVC_INVOKE(f,0x45978a,FC_ENTRY(fc_guest_sincos),g_eax,g_edx,g_ecx);

    FcShotScatter scatter=fc_action_scatter(MEM32(p-40),MEM32(p-32),MEM32(p-28),
                                              MEM32(p-36),MEM32(p-24));
    MEM32(p-32)=scatter.sine;
    MEM32(p-28)=scatter.cosine;
    MEM32(p-24)=scatter.plane;
    MEM32(p-16)=scatter.x;
    MEM32(p-64)=scatter.side;
    MEM32(p-12)=scatter.y;
    MEM32(p-8)=scatter.z;

    uint32_t tx=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER);
    g_ebx=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER+4);
    uint32_t tz=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
    MEM32(p-76)=MEM32(p-52)-tx;
    MEM32(p-72)=MEM32(p-48)-g_ebx;
    g_eax=MEM32(p-44);
    player_sub(g_eax,tz);
    g_eax-=tz;
    MEM32(p-68)=g_eax;
    g_ecx=p-16;
    g_edx=p-76;
    DISPATCHSVC_INVOKE(f,0x459825,FC_ENTRY(fc_guest_dot),g_edx,g_ecx);
    g_ebx=MEM32(p-16);
    tx=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER);
    if (fc_action_reverse(g_eax)) {
        MEM32(p-16)=tx-g_ebx;
        MEM32(p-12)=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER+4)-MEM32(p-12);
        tz=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
        player_sub(tz,MEM32(p-8));
        MEM32(p-8)=tz-MEM32(p-8);
    } else {
        g_ebx+=tx;
        MEM32(p-16)=g_ebx;
        MEM32(p-12)+=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER+4);
        tz=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
        player_add(MEM32(p-8),tz);
        MEM32(p-8)+=tz;
    }
}

static void special_target(uint32_t f) {
    uint32_t p=g_ebp;
    /* Both fields are live after the origin socket callback. Only
       read the one that selects this target's endpoint. */
    FcShotTarget target={.targeted=g_esi!=0,.custom=g_edi!=0};
    if (target.targeted) {
        if (target.custom) {
            g_eax=fc_frame_low8(g_eax,dispatchsvc_byte(g_edi+PC_STRAND_DEF_SOCKET));
            target.socket=(uint8_t)g_eax;
        } else target.kind=dispatchsvc_byte(g_eax+PC_VARIANT_KIND);
    }
    enum FcShotEndpoint endpoint=fc_action_endpoint(FC_SHOT_BY_PLAYER,target);
    if (endpoint==FC_ENDPOINT_FORWARD) {
        g_ecx=MEM32(p+8);
        uint32_t reach=dispatchsvc_i16(g_eax+PC_SHOT_REACH);
        uint32_t dx=dispatchsvc_word(g_ecx+PC_MOTION_FACING_X);
        MEM32(p-16)=fc_action_forward(dx,reach)+MEM32(p-52);
        uint32_t dy=dispatchsvc_word(g_ecx+PC_MOTION_FACING_Y);
        reach=dispatchsvc_i16(g_eax+PC_SHOT_REACH);
        g_ebx=MEM32(p-48);
        uint32_t dz=dispatchsvc_word(g_ecx+PC_MOTION_FACING_Z);
        MEM32(p-12)=fc_action_forward(dy,reach)+g_ebx;
        reach=dispatchsvc_i16(g_eax+PC_SHOT_REACH);
        uint32_t z=fc_action_forward(dz,reach);
        player_add(z,MEM32(p-44));
        MEM32(p-8)=z+MEM32(p-44);
        return;
    }
    if (endpoint==FC_ENDPOINT_SOCKET) {
        fc_frame_cmp8(g_eax,FC_STRAND_LAST_SOCKET);
        g_edx=target.socket;
        g_ecx=p-16;
        g_eax=g_esi+PC_ACTOR_MODEL;
        DISPATCHSVC_INVOKE(f,0x4596f7,FC_ENTRY(fc_guest_frame_socket),g_eax,g_edx,g_ecx);
        return;
    }
    if (endpoint==FC_ENDPOINT_CENTER) {
        fc_frame_cmp8(target.kind,FC_ACTION_SEGMENT);
        MEM32(p-16)=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER);
        MEM32(p-12)=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER+4);
        MEM32(p-8)=dispatchsvc_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
        return;
    }
    if (endpoint==FC_ENDPOINT_EFFECT) {
        g_eax=fc_frame_low16(g_eax,dispatchsvc_half(g_edi+PC_STRAND_DEF_RADIUS));
        FcEffectRadius effect=fc_action_effect_radius((int16_t)g_eax);
        if (effect.use_target) {
            FcHalfRadius half=fc_action_half_radius(dispatchsvc_word(g_esi+PC_SHOT_TARGET_VOLUME));
            player_shift(half.radius,half.carry);
            g_edx=MEM32(p-40)=half.radius;
        } else {
            g_ecx=effect.radius;
            MEM32(p-40)=g_ecx;
            player_shift(g_ecx,0);
        }
    } else {
        g_eax=fc_frame_low16(g_eax,dispatchsvc_half(g_eax+PC_SHOT_SPREAD));
        if (fc_action_spread((int16_t)g_eax,0)==FC_SCATTER_WEAPON) {
            fc_frame_test_value16(g_eax);
            g_edx=MEM32(p-40)=(int16_t)g_eax;
        } else {
            FcHalfRadius half=fc_action_half_radius(dispatchsvc_i16(g_esi+PC_SHOT_TARGET_RADIUS));
            player_shift(half.radius,half.carry);
            g_ecx=MEM32(p-40)=half.radius;
        }
    }
    special_offsets(f);
}

static void special_origin(uint32_t f) {
    uint32_t p=g_ebp;
    g_eax=MEM32(p+8);
    g_ebx=dispatchsvc_word(g_eax+PC_ACTOR_PLAYER);
    g_edi=MEM32(p+12);
    MEM32(p-96)=g_ebx;
    g_ecx=fc_frame_low8(g_ecx,dispatchsvc_byte(pc_weapon_id(g_ebx,g_edi)));
    /* Keep this slot across the sound and socket queries. */
    g_esi=dispatchsvc_word(g_ebx+PC_PLAYER_TARGET);
    player_sub(p,184);
    DISPATCHSVC_INVOKE(f,0x459606,FC_ENTRY(fc_guest_firelookup),g_ecx);
    uint32_t count=pc_ammo(g_ebx,g_edi,FC_AMMO_BOOST);
    MEM8(p-1)=fc_ready_bank((int16_t)dispatchsvc_i16(count));
    g_eax=pc_variant(g_eax,MEM8(p-1)?FC_AMMO_BOOST:FC_AMMO_PRIMARY);
    g_ecx=MEM32(p+8);
    player_test(0);
    g_edx=dispatchsvc_byte(g_eax+PC_VARIANT_SOUND);
    MEM32(p-20)=g_eax;
    DISPATCHSVC_INVOKE(f,0x459637,FC_ENTRY(fc_guest_soundrepeat),g_ecx,g_edx);
    g_eax=dispatchsvc_i16(count);
    if (fc_ready_bank((int16_t)g_eax)==FC_AMMO_PRIMARY)
        g_eax=dispatchsvc_byte(pc_ammo(g_ebx,g_edi,FC_AMMO_PRIMARY));
    g_eax&=1;
    MEM32(p-60)=g_eax;
    g_ecx=MEM32(p-20);
    g_edi=0;
    uint32_t kind=dispatchsvc_byte(g_ecx+PC_VARIANT_KIND);
    if (kind==FC_ACTION_STRAND) {
        g_eax=dispatchsvc_byte(g_ecx+PC_SHOT_SOURCE_EFFECT);
        if (g_eax) {
            g_edi=dispatchsvc_word(pc_shot_effect(1,g_eax));
            if (g_edi && dispatchsvc_byte(g_edi+PC_FX_DEF_KIND)!=FC_STRAND_EFFECT) g_edi=0;
        }
        player_add(g_ebx,PC_SHOT_PLAYER_MODEL);
        g_ebx+=PC_SHOT_PLAYER_MODEL;
        g_edx=p-52;
    } else {
        fc_frame_cmp8(kind,FC_ACTION_STRAND);
        g_ecx=9*g_eax;
        g_edx=g_eax+2*g_ecx;
        g_eax=p-52;
        g_ebx+=g_edx*4+PC_SHOT_PLAYER_MODEL;
    }
    MEM32(p-92)=g_ebx;
    DISPATCHSVC_INVOKE(f,0x4596b0,FC_ENTRY(fc_guest_frame_socket),g_ebx,0,p-52);
    g_eax=MEM32(p-20);
    if (g_edi) {
        g_ecx=fc_frame_low8(g_ecx,dispatchsvc_byte(g_edi+PC_FX_DEF_SUCCESSOR));
        MEM8(p-56)=(uint8_t)g_ecx;
    } else {
        g_edx=fc_frame_low8(g_edx,dispatchsvc_byte(g_eax+PC_SHOT_SOURCE_EFFECT));
        MEM8(p-56)=(uint8_t)g_edx;
    }
    MEM8(p+12)=0;
    special_target(f);
}

static void special_contact(uint32_t f) {
    uint32_t p=g_ebp;
    g_eax=p-88;
    g_ecx=p-16;
    g_edx=p-52;
    DISPATCHSVC_INVOKE(f,0x4598d5,FC_ENTRY(fc_guest_gridwalk),g_edx,g_ecx,g_eax,0,1);
    g_ebx=fc_frame_low8(g_ebx,g_eax);
    if ((uint8_t)g_ebx) {
        g_eax=MEM32(p-88);
        g_edx=MEM32(p-80);
        MEM32(p-16)=g_eax;
        MEM32(p-12)=MEM32(p-84);
        MEM32(p-8)=g_edx;
        MEM8(p+12)=1;
    }
    g_ecx=MEM32(p-20);
    if (dispatchsvc_byte(g_ecx+PC_VARIANT_KIND)==FC_ACTION_POINT) return;
    g_eax=fc_frame_low8(g_eax,MEM8(p-1));
    if ((uint8_t)g_eax) g_eax=fc_frame_low16(g_eax,dispatchsvc_half(g_ecx+PC_SHOT_SPREAD));
    if ((uint8_t)g_ebx) return;
    if (MEM8(p-1) && (int16_t)g_eax>0) {
        g_edx=MEM32(p+8);
        MEM32(f-4)=g_edx;
        g_eax=(int16_t)g_eax;
        g_ecx=dispatchsvc_i16(g_ecx+PC_SHOT_AMOUNT);
        player_shift(g_eax<<4,(g_eax>>28)&1);
        g_eax<<=4;
        MEM32(f-8)=g_eax;
        g_edx=g_esi?g_esi+PC_ACTOR_X:p-16;
        MEM32(f-12)=g_ecx;
        MEM32(f-16)=g_edx;
        if (!g_esi) {
            dispatchsvc_call(0x459956,FC_ENTRY(fc_guest_effectarea),f-20,4);
            return;
        }
        dispatchsvc_call(0x459931,FC_ENTRY(fc_guest_effectarea),f-20,4);
        g_eax=dispatchsvc_word(g_esi+PC_ACTOR_FLAGS);
        if (!(g_eax&0x200000) || (g_eax&128)) return;
    }
    if (!g_esi) return;
    g_ecx=MEM32(p-20);
    MEM8(p-102)=MEM8(p+16);
    g_eax=MEM32(p+8);
    uint32_t strength=dispatchsvc_half(g_ecx+PC_SHOT_AMOUNT);
    player_test(0);
    g_ecx=dispatchsvc_half(g_eax+PC_ACTOR_NUMBER);
    MEM16(p-104)=strength;
    g_edx=p-108;
    MEM32(f-4)=0;
    MEM32(f-8)=g_edx;
    MEM32(f-12)=g_esi;
    MEM32(f-16)=14;
    MEM32(p-108)=g_ecx;
    MEM32(p-100)=g_eax;
    dispatchsvc_callback(0x45998e,g_esi+PC_ACTOR_METHOD,f-20,4);
}

static void special_chain(uint32_t f) {
    uint32_t p=g_ebp;
    g_edx=MEM32(p+16);
    MEM32(f-52)=g_eax;
    MEM32(f-56)=g_edx;
    dispatchsvc_call(0x459a5d,FC_ENTRY(fc_guest_strandbuild),f-60,14);
    g_eax=fc_frame_low8(g_eax,MEM8(p-1));
    if ((uint8_t)g_eax) {
        g_eax=MEM32(p-20)+PC_SHOT_AMOUNT;
        g_edx=MEM32(p+8);
        g_ecx=p-16;
        uint32_t mask=(uint8_t)g_ebx?0u:UINT32_MAX;
        player_flags(FK_TEST,mask,g_esi,0);
        g_ebx=mask&g_esi;
        DISPATCHSVC_INVOKE(f,0x459a89,FC_ENTRY(fc_guest_chainstrike),g_edx,g_ebx,g_ecx,g_eax,g_edi);
    }
}

static void special_custom(uint32_t f) {
    g_edx=g_ebp-16;
    DISPATCHSVC_INVOKE(f,0x4599d5,FC_ENTRY(fc_guest_endpointfixed),g_edx,0,g_eax,0);
    dispatchsvc_effect_fields(f);
    special_chain(f);
}

static void special_effect(uint32_t f) {
    uint32_t p=g_ebp;
    g_ecx=MEM32(p-20);
    g_eax=fc_frame_low8(g_eax,dispatchsvc_byte(g_ecx+PC_VARIANT_KIND));
    switch ((uint8_t)g_eax) {
    case FC_ACTION_STRAND:
        player_test(g_edi);
        if (g_edi) {
            g_eax=fc_frame_low16(g_eax,dispatchsvc_half(g_edi+PC_STRAND_DEF_WIDTH));
            g_ecx=p-52;
            DISPATCHSVC_INVOKE(f,0x4599b2,FC_ENTRY(fc_guest_endpointfixed),g_ecx,0,g_eax,0);
            MEM32(p+16)=g_eax;
            g_eax=fc_frame_low8(g_eax,dispatchsvc_byte(g_edi+PC_STRAND_DEF_FLAGS));
            if (g_eax&FC_STRAND_ZERO_END_WIDTH) player_test(g_eax=0);
            else {
                fc_frame_test8(g_eax,FC_STRAND_ZERO_END_WIDTH);
                g_eax=dispatchsvc_i16(g_edi+PC_STRAND_DEF_WIDTH);
            }
            special_custom(f);
        } else {
            g_eax=p-52;
            DISPATCHSVC_INVOKE(f,0x459a17,FC_ENTRY(fc_guest_endpointfixed),g_eax,0,24,0);
            g_ecx=p-16;
            MEM32(p+16)=g_eax;
            DISPATCHSVC_INVOKE(f,0x459a2c,FC_ENTRY(fc_guest_endpointfixed),g_ecx,0,0,0);
            static const uint32_t defaults[]={32,1,127,127,255,682,0x4000,0xffffd000,0,0,0,1};
            for (unsigned i=0;i<12;i++) MEM32(f-48+4*i)=defaults[i];
            special_chain(f);
        }
        break;
    case 10:
        g_eax=MEM32(p+8);
        g_edx=fc_frame_low8(g_edx,MEM8(p-60));
        g_ecx=dispatchsvc_word(g_eax+PC_ACTOR_PLAYER);
        dispatchsvc_store8(g_ecx+764,g_edx);
        break;
    case FC_ACTION_SEGMENT: {
        uint8_t alternate=MEM8(p-1);
        fc_frame_test8(alternate,alternate);
        g_eax=p-16;
        g_ecx=p-52;
        MEM32(f-4)=g_eax;
        MEM32(f-8)=g_ecx;
        g_edx=dispatchsvc_word(alternate?0x48c854:0x48c858);
        MEM32(f-12)=g_edx;
        if (alternate) dispatchsvc_call(0x459acb,FC_ENTRY(fc_guest_rng_draw_primary),f-16,0);
        else dispatchsvc_call(0x459af3,FC_ENTRY(fc_guest_rng_draw_primary),f-16,0);
        g_eax&=0x1f000;
        uint32_t offset=alternate?0x60000:0x30000;
        player_add(g_eax,offset);
        g_eax+=offset;
        MEM32(f-16)=g_eax;
        MEM32(f-20)=48;
        MEM32(f-24)=alternate?768:512;
        if (alternate) dispatchsvc_call(0x459ae2,FC_ENTRY(fc_guest_segmentquery),f-28,6);
        else dispatchsvc_call(0x459b0a,FC_ENTRY(fc_guest_segmentquery),f-28,6);
        break;
    }
    case FC_ACTION_POINT: {
        uint32_t state=MEM32(p-96);
        g_ecx+=PC_SHOT_AMOUNT;
        player_add(state,PC_SHOT_PLAYER_MODEL);
        g_eax=MEM32(p+8);
        DISPATCHSVC_INVOKE(f,0x459b2d,FC_ENTRY(fc_guest_pointrequest),g_eax,g_eax,g_esi,state+PC_SHOT_PLAYER_MODEL,0,g_ecx);
        MEM8(p+12)=0;
        MEM8(p-56)=0;
        break;
    }
    }
}

static void special_finish(uint32_t f) {
    uint32_t p=g_ebp;
    g_eax=fc_frame_low8(g_eax,MEM8(p+12));
    if ((uint8_t)g_eax) {
        MEM32(p-168)=MEM32(p-16);
        g_edx=MEM32(p-12);
        g_eax=MEM32(p-8);
        g_ecx=MEM32(p-20);
        MEM32(p-164)=g_edx;
        MEM32(p-160)=g_eax;
        MEM8(p-111)=5;
        MEM32(p-184)=2048;
        g_eax=fc_frame_low8(g_eax,dispatchsvc_byte(g_ecx+PC_SHOT_POINT_EFFECT));
        if ((uint8_t)g_eax) {
            fc_frame_test8(g_eax,g_eax);
            g_edx=p-184;
            DISPATCHSVC_INVOKE(f,0x459b85,FC_ENTRY(fc_guest_effectrequest),0,g_eax,g_edx,1,0);
        }
    }
    g_eax=fc_frame_low8(g_eax,MEM8(p-56));
    fc_frame_test8(g_eax,g_eax);
    if ((uint8_t)g_eax) {
        g_edx=MEM32(p-56);
        g_eax=MEM32(p-92);
        g_ecx=p-184;
        MEM32(p-116)=g_eax;
        MEM8(p-112)=0;
        MEM8(p-111)=96;
        DISPATCHSVC_INVOKE(f,0x459bb3,FC_ENTRY(fc_guest_effectrequest),0,g_edx,g_ecx,1,0);
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_esp=p+8;
    g_ebp=MEM32(p);
}

static void special_run(uint32_t f) {
    special_contact(f);
    special_effect(f);
    special_finish(f);
}

void fc_guest_specialdispatch(void) {
    uint32_t f=g_esp-200;
    MEM32(g_esp-4)=g_ebp;
    g_ebp=g_esp-4;
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    special_origin(f);
    special_run(f);
}

void fc_guest_resume_specialdispatch_0(void) { special_run(g_esp); }
void fc_guest_resume_specialdispatch_1(void) {
    uint32_t f=g_esp+16;
    player_add(g_esp,16);
    g_esp=f;
    special_effect(f);
    special_finish(f);
}
void fc_guest_resume_specialdispatch_2(void) {
    uint32_t f=g_esp;
    special_effect(f);
    special_finish(f);
}
void fc_guest_resume_specialdispatch_3(void) {
    uint32_t f=g_esp;
    special_custom(f);
    special_finish(f);
}
void fc_guest_resume_specialdispatch_4(void) {
    uint32_t f=g_esp+48;
    special_chain(f);
    special_finish(f);
}
void fc_guest_resume_specialdispatch_5(void) { special_finish(g_esp); }
