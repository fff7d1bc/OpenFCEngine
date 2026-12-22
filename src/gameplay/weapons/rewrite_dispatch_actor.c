/* Actor fire requests. Start at fc_guest_actordispatch for the normal
   path. A shot chooses an aim, checks its direction, then selects the
   effect from the live descriptor. A few kinds bypass aiming entirely.

   EBP points to the cadence record, ESI to its configuration, EBX to
   the firing actor and EDI to an optional target. The original callers
   also enter individual stages with registers and arguments already set.
   Keep the frame live through callbacks, including on an uncommitted shot. */
#include "gameplay/actors/actor_class.h"
#include "native_dispatchsvc.h"
#include "gameplay/combat/native_health.h"
#include "native_projectile.h"
#include "rewrite_dispatch_layout.h"
#include "rewrite_dispatchsvc_frame.h"
#include "gameplay/player/rewrite_form_layout.h"

#ifndef FC_CLASSIFIER
#define FC_CLASSIFIER(address) ((void)0)
#endif

/* Byte offsets from the four saved registers. The mode word doubles as
   the segment color. An impact and an effect use consecutive scratch areas. */
enum {
    SHOT_SOURCE_ENABLED=19, SHOT_MODE=20, SHOT_POINT_ENABLED=27,
    SHOT_ORIGIN=28, SHOT_DIRECTION=40, SHOT_POINT=52, SHOT_IMPACT=64,
    SHOT_EFFECT=76, SHOT_EFFECT_POSITION=92, SHOT_EFFECT_TYPE=149,
    SHOT_CONTROL=156, SHOT_ACTOR=160, SHOT_PARENT=164, SHOT_COMMIT=168
};

static inline void action_scale(uint32_t value) {
    player_shift(value<<4,(value>>28)&1);
}

static void action_end(uint32_t f) {
    fc_frame_return(f+16);
    player_add(f+16,136);
    g_esp=f+SHOT_CONTROL;
}

/* Rejection has its own cadence and RNG costs. Only a committed shot
   clears pending and draws the adjustment, including for a stale target. */
static void action_reject(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,MEM8(f+SHOT_COMMIT));
    if ((uint8_t)g_eax) {
        uint32_t previous=dispatchsvc_half(g_ebp+PC_CADENCE_SHOTS);
        dispatchsvc_store16(g_ebp+PC_CADENCE_SHOTS,previous+1);
        dispatchsvc_store8(g_ebp+PC_CADENCE_PENDING,0);
        player_flags(FK_NARROW(FK_INC,16),previous<<16,1u<<16,0);
        dispatchsvc_call(0x44de55,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        g_eax=(uint8_t)(g_eax-56);
        uint32_t counter=dispatchsvc_half(g_ebp+PC_CADENCE_TICKS);
        dispatchsvc_store16(g_ebp+PC_CADENCE_TICKS,counter-g_eax);
    }
    g_eax=fc_frame_low8(g_eax,0);
    action_end(f);
}

/* An accepted shot can reach sound even when the caller only probed it. */
static void play_shot_sound(uint32_t f) {
    g_eax=dispatchsvc_word(g_ebx+PC_ACTOR_Z);
    g_ecx=dispatchsvc_word(g_ebx+PC_ACTOR_X);
    player_test(0);
    g_edx=dispatchsvc_byte(g_esi+PC_FIRE_SOUND);
    DISPATCHSVC_INVOKE(f,0x44dfc4,FC_ENTRY(fc_guest_soundpoint),g_edx,g_ecx,g_eax,UINT32_MAX);
    g_eax=fc_frame_low8(g_eax,1);
    action_end(f);
}

static void finish_point_effect(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,MEM8(f+SHOT_POINT_ENABLED));
    if ((uint8_t)g_eax) {
        fc_frame_test8(g_eax,g_eax);
        MEM32(f+SHOT_EFFECT_POSITION)=MEM32(f+SHOT_POINT);
        g_edx=MEM32(f+SHOT_POINT+4);
        g_eax=MEM32(f+SHOT_POINT+8);
        MEM32(f+SHOT_EFFECT_POSITION+4)=g_edx;
        g_edx=fc_frame_low8(g_edx,dispatchsvc_byte(g_esi+PC_SHOT_POINT_EFFECT));
        g_ecx=f+SHOT_EFFECT;
        MEM32(f+SHOT_EFFECT_POSITION+8)=g_eax;
        MEM8(f+SHOT_EFFECT_TYPE)=5;
        MEM32(f+SHOT_EFFECT)=2048;
        DISPATCHSVC_INVOKE(f,0x44dfac,FC_ENTRY(fc_guest_effectrequest),0,g_edx,g_ecx,0,0);
    }
    play_shot_sound(f);
}

/* A saved call can resume here with all five effect arguments present. */
static void send_source_effect(uint32_t f) {
    dispatchsvc_call(0x44df65,FC_ENTRY(fc_guest_effectrequest),f-24,5);
    finish_point_effect(f);
}

/* The effect source is normally the result of the shot. Without a result,
   build its placement on the stack from the firing socket instead. */
static void finish_shot(uint32_t f) {
    g_ecx=fc_frame_low8(g_ecx,MEM8(f+SHOT_COMMIT));
    if (!(uint8_t)g_ecx) { play_shot_sound(f); return; }
    g_ecx=fc_frame_low16(g_ecx,dispatchsvc_half(g_ebp+PC_CADENCE_CHARGES));
    dispatchsvc_store8(g_ebp+PC_CADENCE_PENDING,0);
    if ((int16_t)g_ecx>=0) {
        --g_ecx;
        dispatchsvc_store16(g_ebp+PC_CADENCE_CHARGES,g_ecx);
    }
    g_ecx=fc_frame_low8(g_ecx,MEM8(f+SHOT_SOURCE_ENABLED));
    if (!(uint8_t)g_ecx) { finish_point_effect(f); return; }
    player_test(g_eax);
    MEM32(f-4)=0;
    MEM32(f-8)=0;
    if (g_eax) {
        g_ecx=fc_frame_low8(g_ecx,dispatchsvc_byte(g_esi+PC_SHOT_SOURCE_EFFECT));
        MEM32(f-12)=0;
        MEM32(f-16)=g_ecx;
        MEM32(f-20)=g_eax;
    } else {
        MEM32(f+SHOT_EFFECT_POSITION)=MEM32(f+SHOT_ORIGIN);
        g_eax=MEM32(f+SHOT_ORIGIN+4);
        g_ecx=MEM32(f+SHOT_ORIGIN+8);
        MEM32(f+SHOT_EFFECT_POSITION+4)=g_eax;
        g_eax=fc_frame_low8(g_eax,dispatchsvc_byte(g_esi+PC_SHOT_SOURCE_EFFECT));
        g_edx=f+SHOT_EFFECT;
        MEM32(f-12)=g_edx;
        MEM32(f-16)=g_eax;
        MEM32(f+SHOT_EFFECT_POSITION+8)=g_ecx;
        MEM8(f+SHOT_EFFECT_TYPE)=4;
        MEM32(f-20)=0;
    }
    send_source_effect(f);
}

static void finish_with_packet(uint32_t f) {
    g_eax=MEM32(f+SHOT_MODE);
    finish_shot(f);
}

static void restore_actor_and_finish(uint32_t f) {
    g_ebx=MEM32(f+SHOT_ACTOR);
    finish_with_packet(f);
}

/* Keep the argument order. Some words carry earlier register bits above
   the byte or halfword that the projectile request consumes. */
static void send_projectile(uint32_t f) {
    MEM32(f-4)=g_ecx;
    g_ecx=fc_frame_low8(g_ecx,dispatchsvc_byte(g_esi+PC_SHOT_SOURCE_EFFECT));
    MEM32(f-8)=g_ecx;
    g_ecx=fc_frame_low16(g_ecx,dispatchsvc_half(g_ebp+PC_CADENCE_VALUE));
    MEM32(f-12)=g_ecx;
    g_ecx=fc_frame_low8(g_ecx,dispatchsvc_byte(g_ebp+PC_CADENCE_FIELD));
    MEM32(f-16)=g_ecx;
    MEM32(f-20)=g_edx;
    MEM32(f-24)=MEM32(f+SHOT_MODE);
    MEM32(f-28)=g_edi;
    MEM32(f-32)=g_ebx;
    g_ecx=f+SHOT_DIRECTION;
    g_edx=f+SHOT_ORIGIN;
    MEM32(f-36)=g_ecx;
    MEM32(f-40)=g_edx;
    MEM32(f-44)=g_eax;
    g_eax=g_esi+PC_SHOT_AMOUNT;
    MEM32(f-48)=g_eax;
    dispatchsvc_call(0x44dee7,FC_ENTRY(fc_guest_shotrequest),f-52,12);
    finish_shot(f);
}

/* A clear line is required even for a request without a commit.
   Only some projectile types retain the target after this test. */
static void fire_projectile(uint32_t f) {
    if (g_edi) {
        player_test(g_edi);
        g_edx=g_edi+PC_ACTOR_BOUND_CENTER;
        g_eax=f+SHOT_ORIGIN;
        DISPATCHSVC_INVOKE(f,0x44de36,FC_ENTRY(fc_guest_gridwalk),g_eax,g_edx,0,0,1);
        if (g_eax) {
            action_reject(f);
            return;
        }
    }
    g_eax=fc_frame_low8(g_eax,MEM8(f+SHOT_COMMIT));
    if (!(uint8_t)g_eax) { finish_with_packet(f); return; }
    g_edx=fc_frame_low8(g_edx,dispatchsvc_byte(g_esi+PC_FIRE_ACTION));
    if (!fc_request_uses_target((uint8_t)g_edx)) g_edi=0;
    g_ecx=(dispatchsvc_half(g_ebp+PC_CADENCE_FLAGS)>>12)&3;
    g_eax=dispatchsvc_word(g_esi+PC_FIRE_DESCRIPTORS);
    player_test(g_eax);
    if (g_eax) g_eax=dispatchsvc_word(g_eax);
    send_projectile(f);
}

/* A clear trace delivers method 14 directly. The segment may also
   request a point effect at its endpoint. */
static void fire_segment(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,MEM8(f+SHOT_COMMIT));
    if (!(uint8_t)g_eax) { finish_with_packet(f); return; }
    fc_frame_test8(g_eax,g_eax);
    g_edx=f+SHOT_POINT;
    g_eax=g_edi+PC_ACTOR_BOUND_CENTER;
    g_ecx=f+SHOT_ORIGIN;
    MEM32(f+SHOT_MODE)=0x08087f00;
    DISPATCHSVC_INVOKE(f,0x44dc22,FC_ENTRY(fc_guest_gridwalk),g_ecx,g_eax,g_edx,0,1);
    player_test(g_eax);
    if (!g_eax) {
        g_edx=g_edi+PC_ACTOR_X;
        player_test(g_edi);
        g_eax=dispatchsvc_word(g_edx);
        MEM32(f+SHOT_POINT)=g_eax;
        g_ecx=dispatchsvc_word(g_edx+4);
        MEM32(f+SHOT_POINT+4)=g_ecx;
        g_edx=dispatchsvc_word(g_edx+8);
        MEM32(f+SHOT_POINT+8)=g_edx;
        if (g_edi) {
            MEM8(f+SHOT_IMPACT+PC_IMPACT_KIND)=dispatchsvc_byte(g_esi+PC_FIRE_SEGMENT_KIND);
            g_ecx=fc_frame_low16(g_ecx,dispatchsvc_half(g_esi+PC_SHOT_AMOUNT));
            g_eax=f+SHOT_IMPACT;
            player_test(0);
            g_edx=dispatchsvc_half(g_ebx+PC_ACTOR_NUMBER);
            MEM16(f+SHOT_IMPACT+PC_IMPACT_AMOUNT)=(uint16_t)g_ecx;
            MEM32(f+SHOT_IMPACT)=g_edx;
            MEM32(f+SHOT_IMPACT+PC_PACKET_SOURCE)=g_ebx;
            MEM32(f-16)=FC_HIT_IMPACT;
            MEM32(f-12)=g_edi;
            MEM32(f-8)=g_eax;
            MEM32(f-4)=0;
            dispatchsvc_callback(0x44dc71,g_edi+PC_ACTOR_METHOD,f-20,4);
        }
    }
    g_eax=MEM32(f+SHOT_MODE);
    g_ecx=f+SHOT_POINT;
    g_edx=f+SHOT_ORIGIN;
    MEM8(f+SHOT_SOURCE_ENABLED)=0;
    DISPATCHSVC_INVOKE(f,0x44dc97,FC_ENTRY(fc_guest_segmentquery),320,96,0x30000,g_eax,g_edx,g_ecx);
    if ((uint8_t)g_eax) {
        g_ecx=fc_frame_low8(g_ecx,dispatchsvc_byte(g_esi+PC_SHOT_POINT_EFFECT));
        g_eax=(uint8_t)g_ecx!=0;
        MEM8(f+SHOT_POINT_ENABLED)=(uint8_t)g_eax;
    }
    finish_with_packet(f);
}

enum ShotDelivery { SEND_POINT, QUEUE_CHAIN };

static void request_at_socket(uint32_t f,enum ShotDelivery delivery) {
    g_eax=fc_frame_low8(g_eax,MEM8(f+SHOT_COMMIT));
    if (!(uint8_t)g_eax) { finish_with_packet(f); return; }
    g_ecx=dispatchsvc_word(g_ebp+PC_CADENCE_CONFIG);
    g_edx=fc_frame_low8(g_edx,dispatchsvc_byte(g_ebp+PC_CADENCE_SOCKET));
    player_add(g_ecx,PC_SHOT_AMOUNT);
    g_ecx+=PC_SHOT_AMOUNT;
    g_eax=MEM32(f+SHOT_PARENT);
    if (delivery==SEND_POINT)
        DISPATCHSVC_INVOKE(f,0x44dce2,FC_ENTRY(fc_guest_pointrequest),g_ebx,g_eax,g_edi,g_ebx+PC_ACTOR_MODEL,g_edx,g_ecx);
    else
        DISPATCHSVC_INVOKE(f,0x44dd1c,FC_ENTRY(fc_guest_shotqueue),g_ebx,g_eax,g_edi,g_ebx+PC_ACTOR_MODEL,g_edx,g_ecx);
    MEM8(f+SHOT_SOURCE_ENABLED)=0;
    finish_with_packet(f);
}

/* Modes 10 and 11 issue impact kinds 1 and 8. Keep the final addition
   for the flags seen by the dispatch call. */
static void fire_impact(uint32_t f) {
    g_ecx=fc_frame_low8(g_ecx,MEM8(f+SHOT_COMMIT));
    if (!(uint8_t)g_ecx) { finish_with_packet(f); return; }
    g_eax=(uint8_t)g_eax==FC_ACTION_STRAND?0u:1u-8;
    player_add(g_eax,8);
    g_eax+=8;
    g_ecx=f+SHOT_ORIGIN;
    DISPATCHSVC_INVOKE(f,0x44dd56,FC_ENTRY(fc_guest_impactdispatch),g_ebp,g_ebx,g_ecx,g_edi,g_eax);
    g_eax=0;
    finish_shot(f);
}

static void fire_impact_without_source(uint32_t f) {
    MEM8(f+SHOT_SOURCE_ENABLED)=0;
    fire_impact(f);
}

/* A moving owner and a high arc each supply their own last three arguments. */
static void send_prepared_mine(uint32_t f) {
    g_ecx=f+SHOT_ORIGIN;
    g_edx=g_esi+PC_FIRE_DESCRIPTORS;
    g_eax=g_esi+PC_SHOT_AMOUNT;
    MEM32(f-16)=g_ebx;
    MEM32(f-20)=g_ecx;
    MEM32(f-24)=g_edx;
    MEM32(f-28)=g_eax;
    dispatchsvc_call(0x44ddea,FC_ENTRY(fc_guest_minerequest),f-32,7);
    finish_shot(f);
}

static void fire_mine(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,MEM8(f+SHOT_COMMIT));
    if (!(uint8_t)g_eax) { finish_with_packet(f); return; }
    fc_frame_test8(g_eax,g_eax);
    g_eax=g_esi+PC_SHOT_AMOUNT;
    g_ecx=f+SHOT_ORIGIN;
    g_edx=g_esi+PC_FIRE_DESCRIPTORS;
    DISPATCHSVC_INVOKE(f,0x44dd8e,FC_ENTRY(fc_guest_minerequest),g_eax,g_edx,g_ecx,g_ebx,f+SHOT_DIRECTION,0,MEM32(f+SHOT_MODE));
    finish_shot(f);
}

static void fire_arc_mine(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,MEM8(f+SHOT_COMMIT));
    if (!(uint8_t)g_eax) { finish_with_packet(f); return; }
    MEM32(f-4)=dispatchsvc_i16(g_esi+PC_SHOT_REACH)<<4;
    g_edi+=PC_ACTOR_BOUND_CENTER;
    g_ecx=dispatchsvc_i16(g_esi+PC_SHOT_PREDICTION_RATE);
    g_edx=f+SHOT_ORIGIN;
    g_eax=f+SHOT_DIRECTION;
    action_scale(g_ecx);
    g_ecx<<=4;
    MEM32(f-8)=g_edi;
    MEM32(f-12)=g_edx;
    MEM32(f-16)=g_eax;
    MEM32(f-20)=g_ecx;
    dispatchsvc_call(0x44ddc8,FC_ENTRY(fc_guest_higharc),f-24,5);
    /* Reuse the solved direction for the mine request. */
    g_edx=MEM32(f+SHOT_MODE);
    g_eax=f+SHOT_DIRECTION;
    MEM32(f-4)=g_edx;
    MEM32(f-8)=1;
    MEM32(f-12)=g_eax;
    send_prepared_mine(f);
}

static void fire_area_effect(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,MEM8(f+SHOT_COMMIT));
    if (!(uint8_t)g_eax) { finish_with_packet(f); return; }
    g_ecx=dispatchsvc_word(g_ebp+PC_CADENCE_CONFIG);
    player_add(g_ecx,PC_SHOT_AMOUNT);
    g_ecx+=PC_SHOT_AMOUNT;
    DISPATCHSVC_INVOKE(f,0x44de10,FC_ENTRY(fc_guest_areaeffect),g_ebx,g_ecx,0);
    g_eax=0;
    MEM8(f+SHOT_SOURCE_ENABLED)=0;
    finish_shot(f);
}

/* Read the kind again after aiming. The ten-entry table includes 15
   and 16, both of which take the ordinary projectile path. */
static void select_shot_effect(uint32_t f) {
    uint32_t kind=dispatchsvc_byte(g_esi+PC_FIRE_ACTION);
    g_eax=fc_frame_low8(g_eax,kind);
    g_ecx=kind-8;
    player_sub(g_ecx,9);
    if (g_ecx<=9) FC_SWITCH(0x44e0d8+4*g_ecx);
    switch (kind) {
    case 8:  fire_mine(f); break;
    case 9:  fire_arc_mine(f); break;
    case 10: fire_impact(f); break;
    case FC_ACTION_STRAND: fire_impact_without_source(f); break;
    case FC_ACTION_SEGMENT: fire_segment(f); break;
    case 13: fire_area_effect(f); break;
    case FC_ACTION_POINT: request_at_socket(f,SEND_POINT); break;
    case 17: request_at_socket(f,QUEUE_CHAIN); break;
    default: fire_projectile(f); break;
    }
}

/* Vertical scatter consumes one draw. X and Z share another draw.
   Read the flags after each call. Strict alignment supersedes the
   ordinary rejection mask. */
static void apply_spread(uint32_t f) {
    uint32_t flags=dispatchsvc_byte(g_ebp+PC_CADENCE_FLAGS);
    if (flags&FC_AIM_JITTER_Y) {
        fc_frame_test8(flags,FC_AIM_JITTER_Y);
        dispatchsvc_call(0x44db1f,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        g_ecx=MEM32(f+SHOT_DIRECTION+4);
        g_eax&=8191;
        g_edx=g_ecx+g_eax-4096;
        MEM32(f+SHOT_DIRECTION+4)=g_edx;
    }
    flags=dispatchsvc_byte(g_ebp+PC_CADENCE_FLAGS);
    if (flags&FC_AIM_JITTER_XZ) {
        fc_frame_test8(flags,FC_AIM_JITTER_XZ);
        dispatchsvc_call(0x44db3e,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        g_ecx=MEM32(f+SHOT_DIRECTION)+(g_eax&8191)-4096;
        g_edx=MEM32(f+SHOT_DIRECTION+8);
        g_eax=g_edx+((g_eax>>16)&8191)-4096;
        MEM32(f+SHOT_DIRECTION)=g_ecx;
        MEM32(f+SHOT_DIRECTION+8)=g_eax;
    }
    flags=dispatchsvc_half(g_ebp+PC_CADENCE_FLAGS);
    if (!(flags&FC_AIM_CHECKS)) {
        select_shot_effect(f);
        return;
    }
    player_flags(FK_NARROW(FK_TEST,16),flags<<16,(uint32_t)FC_AIM_CHECKS<<16,0);
    g_ecx=f+SHOT_DIRECTION;
    g_edx=g_ebx+PC_ACTOR_FORWARD;
    DISPATCHSVC_INVOKE(f,0x44db82,FC_ENTRY(fc_guest_dot),g_edx,g_ecx);
    g_ecx=fc_frame_low16(g_ecx,dispatchsvc_half(g_ebp+PC_CADENCE_FLAGS));
    FcShotAlignment aim=fc_action_alignment((uint16_t)g_ecx,(int32_t)g_eax);
    if (aim.direction) {
        g_ecx=(uint16_t)g_ecx;
        g_eax=aim.direction;
        if (aim.direction!=FC_AIM_FRONT) g_edx=aim.direction;
    }
    if (aim.rejected) action_reject(f);
    else select_shot_effect(f);
}

static void use_stored_direction(uint32_t f) {
    g_ebx=MEM32(f+SHOT_ACTOR);
    apply_spread(f);
}

static void copy_facing(uint32_t f) {
    g_edx=dispatchsvc_word(g_ebx+PC_ACTOR_FORWARD);
    MEM32(f+SHOT_DIRECTION)=g_edx;
    g_eax=dispatchsvc_word(g_ebx+PC_ACTOR_FORWARD+4);
    MEM32(f+SHOT_DIRECTION+4)=g_eax;
    g_ecx=dispatchsvc_word(g_ebx+PC_ACTOR_FORWARD+8);
    MEM32(f+SHOT_DIRECTION+8)=g_ecx;
    apply_spread(f);
}

static void aim_forward(uint32_t f) {
    g_ebx=MEM32(f+SHOT_ACTOR);
    copy_facing(f);
}

static void aim_at_target(uint32_t f) {
    g_edx=dispatchsvc_word(g_edi+PC_ACTOR_BOUND_CENTER)-MEM32(f+SHOT_ORIGIN);
    MEM32(f+SHOT_DIRECTION)=g_edx;
    g_eax=dispatchsvc_word(g_edi+PC_ACTOR_CENTER_Y)-MEM32(f+SHOT_ORIGIN+4);
    MEM32(f+SHOT_DIRECTION+4)=g_eax;
    g_ecx=dispatchsvc_word(g_edi+PC_ACTOR_CENTER_Z);
    g_edx=MEM32(f+SHOT_ORIGIN+8);
    player_sub(g_ecx,g_edx);
    g_ecx-=g_edx;
    MEM32(f+SHOT_DIRECTION+8)=g_ecx;
    g_edx=f+SHOT_DIRECTION;
    DISPATCHSVC_INVOKE(f,0x44dad7,FC_ENTRY(fc_guest_normalize),g_edx);
    apply_spread(f);
}

static void aim_or_face_forward(uint32_t f) {
    if (g_edi) aim_at_target(f);
    else copy_facing(f);
}

static void aim_directly(uint32_t f) {
    g_ebx=MEM32(f+SHOT_ACTOR);
    aim_or_face_forward(f);
}

/* Mode 8 can drop a mine using the moving actor instead of a direction. */
static void use_owner_motion(uint32_t f) {
    g_ebx=MEM32(f+SHOT_ACTOR);
    g_eax=dispatchsvc_word(g_ebx+PC_MOTION_SPEED);
    if (g_eax) {
        g_eax=fc_frame_low8(g_eax,MEM8(f+SHOT_COMMIT));
        if (!(uint8_t)g_eax) { finish_with_packet(f); return; }
        fc_frame_test8(g_eax,g_eax);
        g_eax=MEM32(f+SHOT_MODE);
        MEM32(f-4)=g_eax;
        MEM32(f-8)=0;
        MEM32(f-12)=0;
        send_prepared_mine(f);
    } else {
        aim_or_face_forward(f);
    }
}

/* A blinking player or its proxy uses direct aim. Otherwise predict
   the intercept from the target speed and its current direction. */
static void lead_target(uint32_t f) {
    if (!g_edi) {
        aim_forward(f);
        return;
    }
    g_eax=fc_frame_low8(g_eax,dispatchsvc_byte(g_edi+PC_ACTOR_CLASS));
    if ((uint8_t)g_eax==FC_CLASS_PLAYER) {
        g_edx=dispatchsvc_word(g_edi+PC_ACTOR_PLAYER);
        if ((int32_t)dispatchsvc_i16(g_edx+PC_PLAYER_BLINK)>0) { aim_directly(f); return; }
    } else if ((uint8_t)g_eax==FC_CLASS_PLAYER_PROXY) {
        g_eax=dispatchsvc_word(g_edi+PC_PROXY_OWNER);
        g_ecx=dispatchsvc_word(g_eax+PC_ACTOR_PLAYER);
        if ((int32_t)dispatchsvc_i16(g_ecx+PC_PLAYER_BLINK)>0) { aim_directly(f); return; }
    }
    uint32_t speed=dispatchsvc_word(g_edi+PC_MOTION_SPEED);
    uint32_t reach=dispatchsvc_i16(g_esi+PC_SHOT_REACH);
    uint32_t prediction=dispatchsvc_i16(g_esi+PC_SHOT_PREDICTION_RATE);
    action_scale(prediction);
    g_edx=f+SHOT_DIRECTION;
    g_ecx=prediction<<4;
    g_eax=f+SHOT_ORIGIN;
    DISPATCHSVC_INVOKE(f,0x44db0a,FC_ENTRY(fc_guest_leadpoint),g_eax,g_edx,g_ecx,reach<<4,
                       g_edi+PC_ACTOR_BOUND_CENTER,g_edi+PC_MOTION_DIRECTION,speed);
    use_stored_direction(f);
}

static void fire_split(uint32_t f) {
    g_edx=fc_frame_low8(g_edx,MEM8(f+SHOT_COMMIT));
    if (!(uint8_t)g_edx) { restore_actor_and_finish(f); return; }
    g_edx=MEM32(f+SHOT_MODE);
    g_ebx=MEM32(f+SHOT_ACTOR);
    player_flags(FK_TEST,g_eax,255,0);
    MEM32(f-4)=(uint8_t)g_eax;
    MEM32(f-8)=g_edx;
    MEM32(f-12)=g_edi+PC_ACTOR_BOUND_CENTER;
    MEM32(f-16)=g_edi;
    MEM32(f-20)=g_ebx;
    MEM32(f-24)=f+SHOT_ORIGIN;
    g_eax=g_esi+PC_FIRE_DESCRIPTORS;
    g_edx=g_esi+PC_SHOT_AMOUNT;
    MEM32(f-28)=g_eax;
    MEM32(f-32)=g_edx;
    MEM32(f-36)=g_ecx;
    dispatchsvc_call(0x44e00e,FC_ENTRY(fc_guest_splitrequest),f-40,9);
    finish_shot(f);
}

static void fire_shell_burst(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,MEM8(f+SHOT_COMMIT));
    if (!(uint8_t)g_eax) { restore_actor_and_finish(f); return; }
    fc_frame_test8(g_eax,g_eax);
    g_ebx=MEM32(f+SHOT_ACTOR);
    g_ecx=f+SHOT_ORIGIN;
    g_edx=g_esi+PC_FIRE_DESCRIPTORS;
    g_eax=g_esi+PC_SHOT_AMOUNT;
    DISPATCHSVC_INVOKE(f,0x44e044,FC_ENTRY(fc_guest_shellburst),g_eax,g_edx,g_ecx,g_ebx,MEM32(f+SHOT_MODE));
    finish_shot(f);
}

static void spawn_class_seven(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,MEM8(f+SHOT_COMMIT));
    if (!(uint8_t)g_eax) { restore_actor_and_finish(f); return; }
    fc_frame_test8(g_eax,g_eax);
    g_ebx=MEM32(f+SHOT_ACTOR);
    g_eax=f+SHOT_ORIGIN;
    g_ecx=g_esi+PC_FIRE_DESCRIPTORS;
    g_edx=g_esi+PC_SHOT_AMOUNT;
    DISPATCHSVC_INVOKE(f,0x44e07f,FC_ENTRY(fc_guest_spawnclassseven),g_edx,g_ecx,g_eax,g_ebx,g_edi,g_edi+PC_ACTOR_BOUND_CENTER,MEM32(f+SHOT_MODE));
    finish_shot(f);
}

void fc_guest_actordispatch(void) {
    uint32_t f=g_esp-152;
    fc_frame_save(f+16);
    g_ebp=MEM32(f+SHOT_CONTROL);
    g_edi=dispatchsvc_word(g_ebp+PC_CADENCE_TARGET);
    player_test(g_edi);
    if (g_edi) {
        g_eax=dispatchsvc_word(g_edi+PC_ACTOR_ID);
        g_ecx=dispatchsvc_word(g_ebp+PC_CADENCE_TARGET_ID);
        player_sub(g_eax,g_ecx);
        if (g_eax!=g_ecx) {
            action_reject(f);
            return;
        }
    }
    g_ebx=MEM32(f+SHOT_ACTOR);
    g_ecx=f+SHOT_ORIGIN;
    g_edx=dispatchsvc_i8(g_ebp+PC_CADENCE_SOCKET);
    g_eax=g_ebx+PC_ACTOR_MODEL;
    DISPATCHSVC_INVOKE(f,0x44d99b,FC_ENTRY(fc_guest_frame_socket),g_eax,g_edx,g_ecx);
    uint32_t mode=dispatchsvc_half(g_ebp+PC_CADENCE_FLAGS);
    g_eax=fc_frame_low16(g_eax,mode);
    MEM32(f+SHOT_MODE)=fc_action_packet(mode);
    if (!(mode&1024)) g_eax=MEM32(f+SHOT_MODE);
    g_esi=dispatchsvc_word(g_ebp+PC_CADENCE_CONFIG);
    MEM8(f+SHOT_POINT_ENABLED)=0;
    g_eax=fc_frame_low8(g_eax,dispatchsvc_byte(g_esi+PC_SHOT_SOURCE_EFFECT));
    MEM8(f+SHOT_SOURCE_ENABLED)=(uint8_t)g_eax!=0;
    g_ecx=dispatchsvc_byte(g_esi+PC_FIRE_ACTION);
    g_edx=g_ecx-1;
    FcShotRoute route=fc_actor_shot_route((uint8_t)g_ecx);
    if (route.selector!=FC_SHOT_UNCLASSIFIED) {
        FC_CLASSIFIER(0x44e0c0+g_edx);
        g_ebx=route.selector;
        FC_SWITCH(0x44e08c+4*g_ebx);
    }
    switch (route.aim) {
    case FC_SHOT_TARGET:          aim_directly(f); break;
    case FC_SHOT_LEAD:            lead_target(f); break;
    case FC_SHOT_SPLIT:           fire_split(f); break;
    case FC_SHOT_SHELL_BURST:     fire_shell_burst(f); break;
    case FC_SHOT_SPAWN_SEVEN:     spawn_class_seven(f); break;
    case FC_SHOT_FORWARD:         aim_forward(f); break;
    case FC_SHOT_MOVING_MINE:     use_owner_motion(f); break;
    case FC_SHOT_REUSE_DIRECTION: use_stored_direction(f); break;
    case FC_SHOT_SPREAD:          apply_spread(f); break;
    }
}

/* Saved calls rejoin the stage below without repeating earlier effects.
   The mine and source-effect calls already have words below the frame. */
void fc_guest_resume_actordispatch_0(void) { use_owner_motion(g_esp); }
void fc_guest_resume_actordispatch_1(void) { aim_directly(g_esp); }
void fc_guest_resume_actordispatch_2(void) { lead_target(g_esp); }
void fc_guest_resume_actordispatch_3(void) { aim_forward(g_esp); }
void fc_guest_resume_actordispatch_4(void) { copy_facing(g_esp); }
void fc_guest_resume_actordispatch_5(void) { use_stored_direction(g_esp); }
void fc_guest_resume_actordispatch_6(void) { apply_spread(g_esp); }
void fc_guest_resume_actordispatch_7(void) {
    /* Classification already ran. EAX holds a direction bit. */
    g_ecx=(uint16_t)g_ecx;
    if (g_ecx&g_eax) action_reject(g_esp);
    else select_shot_effect(g_esp);
}
void fc_guest_resume_actordispatch_8(void) { select_shot_effect(g_esp); }
void fc_guest_resume_actordispatch_9(void) { fire_segment(g_esp); }
void fc_guest_resume_actordispatch_10(void) { request_at_socket(g_esp,SEND_POINT); }
void fc_guest_resume_actordispatch_11(void) { request_at_socket(g_esp,QUEUE_CHAIN); }
void fc_guest_resume_actordispatch_12(void) { fire_impact_without_source(g_esp); }
void fc_guest_resume_actordispatch_13(void) { fire_impact(g_esp); }
void fc_guest_resume_actordispatch_14(void) { fire_mine(g_esp); }
void fc_guest_resume_actordispatch_15(void) { fire_arc_mine(g_esp); }
void fc_guest_resume_actordispatch_16(void) { send_prepared_mine(g_esp+12); }
void fc_guest_resume_actordispatch_17(void) { fire_area_effect(g_esp); }
void fc_guest_resume_actordispatch_18(void) { fire_projectile(g_esp); }
void fc_guest_resume_actordispatch_19(void) { send_projectile(g_esp); }
void fc_guest_resume_actordispatch_20(void) { restore_actor_and_finish(g_esp); }
void fc_guest_resume_actordispatch_21(void) { finish_with_packet(g_esp); }
void fc_guest_resume_actordispatch_22(void) { finish_shot(g_esp); }
void fc_guest_resume_actordispatch_23(void) { send_source_effect(g_esp+20); }
void fc_guest_resume_actordispatch_24(void) { fire_split(g_esp); }
void fc_guest_resume_actordispatch_25(void) { fire_shell_burst(g_esp); }
void fc_guest_resume_actordispatch_26(void) { spawn_class_seven(g_esp); }
