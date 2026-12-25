/* Actor class lookup and per-class command routing. Continuations
   receive the frame already established by their caller. */
#include "rewrite_teleport_layout.h"
#include "actor_callbacks.h"
#include "actor_dispatch_rules.h"
#include "rewrite_actor_layout.h"
#include "rewrite_component_layout.h"
#include "gameplay/weapons/rewrite_field_layout.h"
#include "rewrite_hinge_frame.h"
#include "gameplay/weapons/rewrite_pickup_layout.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "actor_methods_frame.h"
#include "native_actorsvc.h"
#include "gameplay/ai/native_flight.h"
#include "native_hinge.h"
#include "gameplay/combat/native_health.h"
#include "core/play_session.h"

static inline void router_command_end(uint32_t frame) {
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebx=MEM32(frame+8);
}

/* Authored class IDs are one-based. The index byte is a separate selector. */
static void router_class_result(enum FcActorHandler handler) {
    uint32_t callback=pc_actor_callback(handler);
    if (callback) g_eax=callback;
    else router_zero();
    g_esp+=4;
}

void fc_guest_resolve_actor_method(void) {
    uint32_t type=MEM32(g_esp+4)-1;
    if (type>=FC_CATALOG_CLASSES) {
        router_class_result(FC_ACTOR_NONE);
        return;
    }
    player_test(0);
    g_ecx=fc_catalog_slot(type+1);
    FC_SWITCH(0x41a9f4+4*g_ecx);
    router_class_result(fc_catalog_handler(g_ecx));
}

void fc_guest_resume_resolve_actor_method_0(void) { router_class_result(FC_ACTOR_ACTIVATION_CENTER); }
void fc_guest_resume_resolve_actor_method_1(void) { router_class_result(FC_ACTOR_FLIGHT); }
void fc_guest_resume_resolve_actor_method_2(void) { router_class_result(FC_ACTOR_STRATEGIST); }
void fc_guest_resume_resolve_actor_method_3(void) { router_class_result(FC_ACTOR_PLAYER); }
void fc_guest_resume_resolve_actor_method_4(void) { router_class_result(FC_ACTOR_ANIMATED); }
void fc_guest_resume_resolve_actor_method_5(void) { router_class_result(FC_ACTOR_AIMING); }
void fc_guest_resume_resolve_actor_method_6(void) { router_class_result(FC_ACTOR_MOVING_SUPPORT); }
void fc_guest_resume_resolve_actor_method_7(void) { router_class_result(FC_ACTOR_LINKED_MODEL); }
void fc_guest_resume_resolve_actor_method_8(void) { router_class_result(FC_ACTOR_FIXED_SUPPORT); }
void fc_guest_resume_resolve_actor_method_9(void) { router_class_result(FC_ACTOR_CLASS_13); }
void fc_guest_resume_resolve_actor_method_10(void) { router_class_result(FC_ACTOR_PICKUP); }
void fc_guest_resume_resolve_actor_method_11(void) { router_class_result(FC_ACTOR_SUPPLY_PAD); }
void fc_guest_resume_resolve_actor_method_12(void) { router_class_result(FC_ACTOR_CARRIER); }
void fc_guest_resume_resolve_actor_method_13(void) { router_class_result(FC_ACTOR_PLATFORM); }
void fc_guest_resume_resolve_actor_method_14(void) { router_class_result(FC_ACTOR_FIELD); }
void fc_guest_resume_resolve_actor_method_15(void) { router_class_result(FC_ACTOR_RIG); }
void fc_guest_resume_resolve_actor_method_16(void) { router_class_result(FC_ACTOR_SQUAD); }
void fc_guest_resume_resolve_actor_method_17(void) { router_class_result(FC_ACTOR_TELEPORT); }
void fc_guest_resume_resolve_actor_method_18(void) { router_class_result(FC_ACTOR_FORCE); }
void fc_guest_resume_resolve_actor_method_19(void) { router_class_result(FC_ACTOR_VIDEO); }
void fc_guest_resume_resolve_actor_method_20(void) { router_class_result(FC_ACTOR_MARKER); }
void fc_guest_resume_resolve_actor_method_21(void) { router_class_result(FC_ACTOR_TRIGGER); }
void fc_guest_resume_resolve_actor_method_22(void) { router_class_result(FC_ACTOR_NONE); }

/* Class 23 is a programmatically constructed fallback for remains. */
enum plain_action {
    PLAIN_SIZE,
    PLAIN_INIT,
    PLAIN_EMPTY,
    PLAIN_COMMON
};

static void plain_command(enum plain_action action) {
    uint32_t sp=g_esp;
    switch (action) {
    case PLAIN_SIZE: g_eax=160; break;
    case PLAIN_INIT:
        g_eax=MEM32(sp+16);
        g_ecx=MEM32(sp+12);
        g_edx=MEM32(sp+8);
        ROUTERSVC_INVOKE(sp,0x41fc48,FC_ENTRY(fc_guest_alignactor),g_edx,g_ecx,g_eax);
        router_zero();
        break;
    case PLAIN_EMPTY: router_zero(); break;
    case PLAIN_COMMON:
        g_edx=MEM32(sp+12);
        g_eax=MEM32(sp+8);
        ROUTERSVC_INVOKE(sp,0x41fc66,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_eax,g_edx,MEM32(sp+16));
        break;
    }
    g_esp=sp+4;
}

void fc_guest_remains_method(void) {
    static const enum plain_action routes[]={PLAIN_SIZE,PLAIN_INIT,PLAIN_COMMON,PLAIN_EMPTY,PLAIN_COMMON,PLAIN_EMPTY};
    g_ecx=MEM32(g_esp+4);
    g_eax=g_ecx-1;
    player_sub(g_eax,5);
    if (g_eax<6) FC_SWITCH(0x41fc70+4*g_eax);
    plain_command(g_eax<6?routes[g_eax]:PLAIN_COMMON);
}

void fc_guest_resume_remains_method_0(void) { plain_command(PLAIN_SIZE); }
void fc_guest_resume_remains_method_1(void) { plain_command(PLAIN_INIT); }
void fc_guest_resume_remains_method_2(void) { plain_command(PLAIN_EMPTY); }
void fc_guest_resume_remains_method_3(void) { plain_command(PLAIN_COMMON); }

/* Class 26 reuses animated initialization. Stage seven gates both damage and reaction. */
enum rig_action {
    RIG_SIZE,
    RIG_INIT,
    RIG_LIFE,
    RIG_TOUCH,
    RIG_NOTIFY,
    RIG_QUERY,
    RIG_STOP,
    RIG_TICK,
    RIG_DRAW,
    RIG_FIELD,
    RIG_STAGE,
    RIG_COMMON
};

static int rig_held(uint32_t actor) {
    uint32_t stage=routersvc_byte(actor+0x15f);
    fc_frame_cmp8(stage,7);
    return stage==7;
}

static void rig_command(enum rig_action action) {
    uint32_t f=g_esp;
    switch (action) {
    case RIG_SIZE: g_eax=360; break;
    case RIG_INIT:
        g_edx=MEM32(f+24);
        g_ecx=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x41aaf7,FC_ENTRY(fc_guest_riginit),g_eax,g_ecx,g_edx,MEM32(f+28));
        router_zero();
        break;
    case RIG_LIFE:
        g_edx=MEM32(f+24);
        g_ecx=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x41ab10,FC_ENTRY(fc_guest_followcontact),g_eax,g_ecx,g_edx);
        router_zero();
        break;
    case RIG_TOUCH:
        g_ecx=MEM32(f+20);
        if (!rig_held(g_ecx)) {
            g_edx=MEM32(f+24);
            ROUTERSVC_INVOKE(f,0x41ab3b,FC_ENTRY(fc_guest_rigtouch),g_eax,g_ecx,g_edx,MEM32(f+28));
        }
        router_zero();
        break;
    case RIG_NOTIFY:
        g_esi=MEM32(f+20);
        if (!rig_held(g_esi)) {
            g_ecx=MEM32(f+28);
            g_edi=MEM32(f+24);
            ROUTERSVC_INVOKE(f,0x41ab66,FC_ENTRY(fc_guest_common_actor_method),g_eax,g_esi,g_edi,g_ecx);
            g_edx=routersvc_word(g_edi+8);
            ROUTERSVC_INVOKE(f,0x41ab73,FC_ENTRY(fc_guest_rigevent),g_esi,g_edx);
        }
        router_zero();
        break;
    case RIG_QUERY:
        /* Command nine preserves the signed common result across the
           follow-up. At stage seven it returns the actor itself. */
        g_edi=MEM32(f+20);
        if (rig_held(g_edi)) g_eax=MEM32(f+20);
        else {
            g_ecx=MEM32(f+28);
            g_ebx=MEM32(f+24);
            ROUTERSVC_INVOKE(f,0x41ab9a,FC_ENTRY(fc_guest_common_actor_method),g_eax,g_edi,g_ebx,g_ecx);
            player_test(g_esi=g_eax);
            if ((int32_t)g_esi>0) {
                g_edx=routersvc_word(g_ebx+8);
                ROUTERSVC_INVOKE(f,0x41abad,FC_ENTRY(fc_guest_rigevent),g_edi,g_edx);
            }
            g_eax=g_esi;
        }
        break;
    case RIG_STOP:
        g_eax=MEM32(f+20);
        if (!rig_held(g_eax)) ROUTERSVC_INVOKE(f,0x41abd3,FC_ENTRY(fc_guest_rigstop),g_eax);
        router_zero();
        break;
    case RIG_TICK:
        g_eax=MEM32(f+28);
        g_ecx=MEM32(f+24);
        g_edx=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x41abf0,FC_ENTRY(fc_guest_patrolmotion),g_edx,g_ecx,g_eax);
        router_zero();
        break;
    case RIG_DRAW:
        g_eax=MEM32(f+20);
        g_ecx=fc_frame_low8(g_ecx,routersvc_byte(g_eax+0x163));
        ROUTERSVC_INVOKE(f,0x41ac0a,FC_ENTRY(fc_guest_actordraw),g_eax,g_ecx);
        break;
    case RIG_STAGE:
        g_ecx=MEM32(f+20);
        player_test(0);
        g_eax=routersvc_byte(g_ecx+0x163);
        break;
    case RIG_FIELD:
        player_sub(g_edx,6);
        if (g_edx==6) {
            g_edx=MEM32(f+20);
            g_eax=routersvc_i16(g_edx+0x11e);
            break;
        }
        /* fall through */
    case RIG_COMMON: {
        uint32_t payload=g_edx;
        g_ecx=MEM32(f+28);
        g_edx=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x41ac46,FC_ENTRY(fc_guest_common_actor_method),g_eax,g_edx,payload,g_ecx);
        break;
    }
    }
    router_command_end(f);
    g_esp=f+16;
}

void fc_guest_patrol_actor_method(void) {
    static const enum rig_action routes[]={
        RIG_SIZE,RIG_INIT,RIG_DRAW,RIG_STOP,RIG_COMMON,RIG_TICK,RIG_COMMON,RIG_COMMON,
        RIG_QUERY,RIG_COMMON,RIG_TOUCH,RIG_FIELD,RIG_LIFE,RIG_NOTIFY,RIG_COMMON,RIG_STAGE
    };
    g_eax=MEM32(g_esp+4);
    g_edx=MEM32(g_esp+12);
    fc_frame_save_ebx_esi_edi(g_esp);
    g_esp-=12;
    g_ecx=g_eax-1;
    player_sub(g_ecx,15);
    if (g_ecx<16) FC_SWITCH(0x41ac54+4*g_ecx);
    rig_command(g_ecx<16?routes[g_ecx]:RIG_COMMON);
}

void fc_guest_resume_patrol_actor_method_0(void) { rig_command(RIG_SIZE); }
void fc_guest_resume_patrol_actor_method_1(void) { rig_command(RIG_INIT); }
void fc_guest_resume_patrol_actor_method_2(void) { rig_command(RIG_LIFE); }
void fc_guest_resume_patrol_actor_method_3(void) { rig_command(RIG_TOUCH); }
void fc_guest_resume_patrol_actor_method_4(void) { rig_command(RIG_NOTIFY); }
void fc_guest_resume_patrol_actor_method_5(void) { rig_command(RIG_QUERY); }
void fc_guest_resume_patrol_actor_method_6(void) { rig_command(RIG_STOP); }
void fc_guest_resume_patrol_actor_method_7(void) { rig_command(RIG_TICK); }
void fc_guest_resume_patrol_actor_method_8(void) { rig_command(RIG_DRAW); }
void fc_guest_resume_patrol_actor_method_9(void) { rig_command(RIG_FIELD); }
void fc_guest_resume_patrol_actor_method_10(void) { rig_command(RIG_STAGE); }
void fc_guest_resume_patrol_actor_method_11(void) { rig_command(RIG_COMMON); }

static inline void relay_enter(void) {
    g_ecx=MEM32(g_esp+4);
    MEM32(g_esp-4)=g_esi;
    MEM32(g_esp-8)=g_edi;
    g_esi=MEM32(g_esp+8);
    g_esp-=8;
    g_eax=g_ecx-1;
}

static inline void relay_end(uint32_t f) {
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_esp=f+12;
}

/* An authored class 11 model and the child created by component_links
   share this handler. Only the child has an aiming component as parent. */
/* Method 10 lets the scheduler test unrelated actors for contact.
   The caller sees the answer in its fourth argument as well as AL.
   A parent match clears that byte before the extra actor is read. */
static void link_pair_query(uint32_t f) {
    g_eax=MEM32(f+16);
    g_ecx=MEM32(f+20);
    MEM8(f+24)=1;
    g_eax=routersvc_word(g_eax+PC_LINKED_PARENT);
    if (g_eax==g_ecx) MEM8(f+24)=0;
    if (g_eax && routersvc_word(g_eax+PC_COMPONENT_EXTRA)==g_ecx) MEM8(f+24)=0;
    g_eax=MEM32(f+24);
    fc_frame_test32(g_eax,255);
    g_eax&=255;
}

static void link_common(uint32_t f) {
    g_edx=MEM32(f+24);
    g_eax=MEM32(f+20);
    ROUTERSVC_INVOKE(f,0x41cf2c,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_esi,g_eax,g_edx);
}

/* A standalone model returns the common handler's result. An attached
   model always returns zero, including after a call to its parent. */
static void link_hit(uint32_t f,enum FcLinkedModelAction action) {
    player_test(g_eax=routersvc_word(g_esi+PC_LINKED_PARENT));
    switch (fc_linked_model_hit(action,g_eax!=0)) {
    case FC_LINK_COMMON_HIT:
        link_common(f);
        return;
    case FC_LINK_IGNORE_PACKET:
        break;
    case FC_LINK_CALL_PARENT:
        g_edx=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x41ced5,FC_ENTRY(fc_guest_aiming_component_method),g_ecx,g_eax,g_edx,MEM32(f+24));
        break;
    }
    router_zero();
}

static void link_command(enum FcLinkedModelAction action) {
    uint32_t f=g_esp;
    switch (action) {
    case FC_LINK_SIZE: g_eax=PC_LINKED_BYTES; break;
    case FC_LINK_INIT:
        g_eax=MEM32(f+24);
        g_ecx=MEM32(f+20);
        g_edx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x41ce6c,FC_ENTRY(fc_guest_linkinit),g_edx,g_ecx,g_eax);
        break;
    case FC_LINK_PAIR_QUERY: link_pair_query(f); break;
    case FC_LINK_TICK:
        g_esi=MEM32(f+16);
        g_edi=g_esi+PC_ACTOR_MODEL;
        g_eax=routersvc_word(g_edi);
        g_ecx=routersvc_word(g_eax+PC_COMPONENT_MODEL_ANIM);
        if (g_ecx) {
            player_test(g_ecx);
            g_ecx=MEM32(f+20);
            g_edx=g_esi+PC_LINKED_ANIMATION;
            ROUTERSVC_INVOKE(f,0x41cf02,FC_ENTRY(fc_guest_clip_step),g_esi,g_edx,g_ecx,0);
            g_eax=routersvc_i16(g_esi+PC_LINKED_ANIM_FRAME);
            ROUTERSVC_INVOKE(f,0x41cf13,FC_ENTRY(fc_guest_frame_bounds),g_edi,g_eax);
        }
        router_zero();
        break;
    case FC_LINK_PACKET:
    case FC_LINK_CONTACT:
    case FC_LINK_IMPACT: link_hit(f,action); break;
    case FC_LINK_COMMON: link_common(f); break;
    }
    relay_end(f);
}

void fc_guest_linked_model_method(void) {
    relay_enter();
    player_sub(g_eax,13);
    if (g_eax>=14) {
        link_command(FC_LINK_COMMON);
        return;
    }
    player_test(0);
    g_edx=fc_linked_model_action(g_ecx);
    FC_SWITCH(0x41cf38+4*g_edx);
    link_command(g_edx);
}

void fc_guest_resume_linked_model_method_0(void) { link_command(FC_LINK_SIZE); }
void fc_guest_resume_linked_model_method_1(void) { link_command(FC_LINK_INIT); }
void fc_guest_resume_linked_model_method_2(void) { link_command(FC_LINK_PAIR_QUERY); }
void fc_guest_resume_linked_model_method_3(void) { link_command(FC_LINK_PACKET); }
void fc_guest_resume_linked_model_method_4(void) { link_command(FC_LINK_CONTACT); }
void fc_guest_resume_linked_model_method_5(void) { link_command(FC_LINK_TICK); }
void fc_guest_resume_linked_model_method_6(void) { link_command(FC_LINK_COMMON); }

/* Class 27 has a separate deployment state and model visibility mask. */
enum field_action {
    FIELD_SIZE,
    FIELD_INIT,
    FIELD_DRAW,
    FIELD_STOP,
    FIELD_TICK,
    FIELD_STAGE,
    FIELD_COMMON
};

static enum field_action field_method(uint32_t method) {
    switch (method) {
    case FC_ACTOR_SIZE_METHOD: return FIELD_SIZE;
    case FC_ACTOR_INIT_METHOD: return FIELD_INIT;
    case FC_ACTOR_DRAW_METHOD: return FIELD_DRAW;
    case FC_ACTOR_DEATH_METHOD: return FIELD_STOP;
    case FC_ACTOR_TICK_METHOD: return FIELD_TICK;
    case 16: return FIELD_STAGE;
    default: return FIELD_COMMON;
    }
}

static int field_stop(uint32_t f) {
    uint32_t stage=routersvc_byte(g_esi+0xdc);
    if (stage==4) return 1;
    if (stage==5) {
        player_flags(FK_DEC,1,1,0);
        return 0;
    }
    g_eax=routersvc_word(g_esi+40);
    player_test(g_edx=routersvc_word(g_eax+16));
    if (!g_edx) return 0;
    uint32_t animation=routersvc_byte(g_esi+0x112);
    if (animation==255) {
        fc_frame_cmp8(255,255);
        return 0;
    }
    g_edi=1;
    fc_frame_test32(fc_frame_low8(g_eax,animation),255);
    g_eax=animation;
    g_ecx=g_esi+200;
    ROUTERSVC_INVOKE(f,0x41d1f5,FC_ENTRY(fc_guest_clip_select),g_ecx,g_eax,1,1);

    /* The tag and channel are subregister writes. Keep the high
       portions returned by animation setup in both arguments. */
    g_edx=routersvc_word(g_esi+36);
    g_ecx=fc_frame_low8(g_ecx,routersvc_byte(g_esi+32));
    g_edx|=g_edi;
    routersvc_store(g_esi+36,g_edx);
    g_edx=fc_frame_low8(g_edx,(routersvc_byte(g_esi+25)>>3)&30);
    player_flags(FK_NARROW(FK_TEST,16),0,0,0);
    g_eax=fc_frame_low16(g_eax,g_edx&255);
    MEM32(f-4)=0;
    MEM32(f-8)=g_eax;
    MEM32(f-12)=0;
    MEM32(f-16)=g_esi;
    MEM32(f-20)=g_ecx;
    routersvc_store16(g_esi+28,g_edi);
    routersvc_store8(g_esi+220,4);
    routersvc_call(0x41d228,FC_ENTRY(fc_guest_impactrequest),f-24,5);
    return 1;
}

static void field_command(enum field_action action) {
    uint32_t f=g_esp;
    switch (action) {
    case FIELD_SIZE: g_eax=276; break;
    case FIELD_INIT:
        g_eax=MEM32(f+24);
        g_esi=MEM32(f+20);
        g_edi=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x41d16d,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_edi,g_esi,g_eax);
        ROUTERSVC_INVOKE(f,0x41d177,FC_ENTRY(fc_guest_deployinit),g_edi,g_esi);
        break;
    case FIELD_TICK:
        g_ecx=MEM32(f+20);
        g_edx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x41d18c,FC_ENTRY(fc_guest_deploymotion),g_edx,g_ecx);
        break;
    case FIELD_DRAW:
        g_eax=MEM32(f+16);
        g_ecx=fc_frame_low8(g_ecx,routersvc_byte(g_eax+0x111));
        ROUTERSVC_INVOKE(f,0x41d1a3,FC_ENTRY(fc_guest_actordraw),g_eax,g_ecx);
        break;
    case FIELD_STAGE:
        g_edx=MEM32(f+16);
        player_test(0);
        g_eax=routersvc_byte(g_edx+0x111);
        break;
    case FIELD_STOP:
        if (field_stop(f)) {router_zero(); break;}
        /* fall through */
    case FIELD_COMMON:
        g_edx=MEM32(f+24);
        g_eax=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x41d246,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_esi,g_eax,g_edx);
        break;
    }
    relay_end(f);
}

void fc_guest_deployable_actor_method(void) {
    relay_enter();
    player_sub(g_eax,15);
    if (g_eax>15) {
        field_command(FIELD_COMMON);
        return;
    }
    player_test(0);
    g_edx=field_method(g_ecx);
    FC_SWITCH(0x41d254+4*g_edx);
    field_command(g_edx);
}

void fc_guest_resume_deployable_actor_method_0(void) { field_command(FIELD_SIZE); }
void fc_guest_resume_deployable_actor_method_1(void) { field_command(FIELD_INIT); }
void fc_guest_resume_deployable_actor_method_2(void) { field_command(FIELD_TICK); }
void fc_guest_resume_deployable_actor_method_3(void) { field_command(FIELD_DRAW); }
void fc_guest_resume_deployable_actor_method_4(void) { field_command(FIELD_STAGE); }
void fc_guest_resume_deployable_actor_method_5(void) { field_command(FIELD_STOP); }
void fc_guest_resume_deployable_actor_method_6(void) { field_command(FIELD_COMMON); }

/* Class 9 supplies the shared flight behavior used by the PA Fortress. */
enum fly_action {
    FLY_SIZE,
    FLY_INIT,
    FLY_TICK,
    FLY_STOP,
    FLY_COMMON
};

static enum fly_action fly_method(uint32_t method) {
    switch (method) {
    case FC_ACTOR_SIZE_METHOD: return FLY_SIZE;
    case FC_ACTOR_INIT_METHOD: return FLY_INIT;
    case FC_ACTOR_TICK_METHOD: return FLY_TICK;
    case FC_ACTOR_DEATH_METHOD: return FLY_STOP;
    default: return FLY_COMMON;
    }
}

static void fly_scatter(uint32_t f) {
    g_edx=g_esi+PC_AIRCRAFT_DIRECTION;
    g_ecx=g_esi+PC_AIRCRAFT_GOAL;
    MEM32(f-4)=g_ecx;
    g_edi=routersvc_word(g_edx);
    g_eax=routersvc_word(g_esi+PC_AIRCRAFT_SPEED);
    routersvc_store(g_ecx,g_edi);
    MEM32(f-8)=g_eax;
    g_edi=routersvc_word(g_edx+4);
    routersvc_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_AIRCRAFT_FALLING);
    routersvc_store(g_ecx+4,g_edi);
    g_edx=routersvc_word(g_edx+8);
    routersvc_store(g_ecx+8,g_edx);
    routersvc_call(0x4202fe,FC_ENTRY(fc_guest_scale_xyz),f-12,2);

    /* Each axis consumes a fresh draw, even when the previous offset
       is zero. Keep the signed 12-bit range centered on zero. */
    static const uint32_t draws[]={0x420306,0x42031b,0x420330};
    for (unsigned axis=0;axis<3;++axis) {
        routersvc_call(draws[axis],FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        player_sub(g_eax&FC_FLIGHT_BANK_MASK,FC_FLIGHT_BANK_CENTER);
        g_eax=fc_flight_bank_kick(g_eax);
        routersvc_store(g_esi+PC_AIRCRAFT_BANK+4*axis,g_eax);
    }
}

static int fly_stop(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,routersvc_byte(g_esi+PC_AIRCRAFT_MOVEMENT));
    fc_frame_cmp8(g_eax,FC_AIRCRAFT_WAIT_RESET);
    switch (fc_flight_stop((uint8_t)g_eax)) {
    case FC_STOP_FORWARD: return 0;
    case FC_STOP_KEEP_FALLING: return 1;
    case FC_STOP_CHOOSE: break;
    }

    uint8_t type=routersvc_byte(g_esi+PC_ACTOR_CLASS);
    fc_frame_cmp8(type,FC_CLASS_CAPTAIN);
    if (type!=FC_CLASS_CAPTAIN) {
        routersvc_call(0x4202b2,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        g_eax&=FC_STOP_ROLL_MASK;
        fc_frame_cmp8(g_eax,FC_STOP_SCATTER_COUNT);
    }
    if (fc_flight_stop_scatters(type,g_eax)) {
        fly_scatter(f);
        return 1;
    }

    /* Preserve the second read after the draw. Only a class change
       during the call can put the actor into reset wait here. */
    type=routersvc_byte(g_esi+PC_ACTOR_CLASS);
    fc_frame_cmp8(type,FC_CLASS_CAPTAIN);
    if (type!=FC_CLASS_CAPTAIN) return 0;
    routersvc_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_AIRCRAFT_WAIT_RESET);
    return 1;
}

static void fly_command(enum fly_action action) {
    uint32_t f=g_esp;
    switch (action) {
    case FLY_SIZE: g_eax=308; break;
    case FLY_INIT:
        g_eax=MEM32(f+24);
        g_ecx=MEM32(f+20);
        g_edx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x420275,FC_ENTRY(fc_guest_flightinit),g_edi,g_edx,g_ecx,g_eax);
        break;
    case FLY_TICK: {
        uint32_t elapsed=g_eax=MEM32(f+20);
        uint32_t aircraft=g_ecx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x42028b,FC_ENTRY(fc_guest_flightstep),g_edi,aircraft,elapsed);
        break;
    }
    case FLY_STOP:
        if (fly_stop(f)) {router_zero(); break;}
        /* fall through */
    case FLY_COMMON:
        g_ecx=MEM32(f+24);
        g_edx=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x420356,FC_ENTRY(fc_guest_common_actor_method),g_edi,g_esi,g_edx,g_ecx);
        break;
    }
    relay_end(f);
}

/* Ordinary aircraft and La Cantina's Sky Fortress share class 9.
   The class 37 handler can also delegate individual messages here. */
void fc_guest_aircraft_method(void) {
    MEM32(g_esp-4)=g_esi;
    MEM32(g_esp-8)=g_edi;
    g_esi=MEM32(g_esp+8);
    g_edi=MEM32(g_esp+4);
    g_esp-=8;
    g_eax=g_edi-1;
    player_sub(g_eax,5);
    if (g_eax<6) FC_SWITCH(0x420364+4*g_eax);
    fly_command(fly_method(g_edi));
}

void fc_guest_resume_aircraft_method_0(void) { fly_command(FLY_SIZE); }
void fc_guest_resume_aircraft_method_1(void) { fly_command(FLY_INIT); }
void fc_guest_resume_aircraft_method_2(void) { fly_command(FLY_TICK); }
void fc_guest_resume_aircraft_method_3(void) { fly_command(FLY_STOP); }
void fc_guest_resume_aircraft_method_4(void) { fly_command(FLY_COMMON); }

/* Class 37 is the PA strategist. Its unhandled commands reach class 9. */
enum lead_action {
    LEAD_SIZE,
    LEAD_INIT,
    LEAD_RESET,
    LEAD_TICK,
    LEAD_PACKET,
    LEAD_OBJECT,
    LEAD_IDENTITY,
    LEAD_COMMON,
    LEAD_MARK
};

static enum lead_action lead_method(uint32_t method) {
    switch (method) {
    case FC_ACTOR_SIZE_METHOD: return LEAD_SIZE;
    case FC_ACTOR_INIT_METHOD: return LEAD_INIT;
    case FC_ACTOR_DEATH_METHOD: return LEAD_RESET;
    case FC_ACTOR_TICK_METHOD: return LEAD_TICK;
    case FC_HIT_PACKET: return LEAD_PACKET;
    case FC_HIT_CONTACT: return LEAD_OBJECT;
    case FC_HIT_IMPACT: return LEAD_IDENTITY;
    default: return LEAD_COMMON;
    }
}

static void lead_mark(void) {
    g_eax=routersvc_word(PC_SESSION);
    routersvc_store(g_eax+PC_SESSION_EVENT,5);
}

static void lead_id(uint32_t actor) {
    g_edx=routersvc_word(PC_PLAYER_ACTORS);
    g_eax=fc_frame_low16(g_eax,routersvc_half(actor+PC_ACTOR_NUMBER));
    uint32_t id=routersvc_half(g_edx+PC_ACTOR_NUMBER);
    player_flags(FK_NARROW(FK_CMP,16),g_eax<<16,id<<16,(uint16_t)g_eax<id);
    if ((uint16_t)g_eax==id) lead_mark();
}

static void lead_command(enum lead_action action) {
    uint32_t f=g_esp;
    int forward=1;
    switch (action) {
    case LEAD_SIZE:
        g_eax=312;
        forward=0;
        break;
    case LEAD_INIT:
        g_eax=MEM32(f+24);
        g_ecx=MEM32(f+20);
        g_edx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x4210d1,FC_ENTRY(fc_guest_sky_captain_init),g_edi,g_edx,g_ecx,g_eax);
        forward=0;
        break;
    case LEAD_TICK: {
        uint32_t captain=g_eax=MEM32(f+16);
        uint32_t state=routersvc_byte(captain+PC_AIRCRAFT_MOVEMENT);
        if (state!=FC_AIRCRAFT_WAIT_RESET) {
            fc_frame_cmp8(state,FC_AIRCRAFT_WAIT_RESET);
            uint32_t elapsed=g_ecx=MEM32(f+20);
            ROUTERSVC_INVOKE(f,0x4210f0,FC_ENTRY(fc_guest_recovery),g_edi,captain,elapsed);
        }
        router_zero();
        forward=0;
        break;
    }
    case LEAD_RESET: {
        uint32_t state=routersvc_byte(g_esi+PC_AIRCRAFT_MOVEMENT);
        fc_frame_cmp8(state,FC_AIRCRAFT_WAIT_RESET);
        if (state!=FC_AIRCRAFT_WAIT_RESET) break;
        g_edx=fc_frame_low16(g_edx,routersvc_half(0x511f58));
        uint32_t timer=g_esi+PC_AIRCRAFT_RESET_TIMER;
        routersvc_store16(timer,fc_flight_countdown(routersvc_half(timer),(uint16_t)g_edx));
        uint32_t left=routersvc_half(timer);
        if (fc_captain_reset_due(left)) {
            player_flags(FK_NARROW(FK_CMP,16),left<<16,0,0);
            ROUTERSVC_INVOKE(f,0x421123,FC_ENTRY(fc_guest_recoveryreset),g_esi);
        }
        router_zero();
        forward=0;
        break;
    }
    case LEAD_PACKET:
        player_test(g_eax=routersvc_word(g_ecx+8));
        if (g_eax) lead_id(g_eax);
        break;
    case LEAD_OBJECT:
        player_test(g_ecx);
        if (g_ecx) lead_id(g_ecx);
        break;
    case LEAD_IDENTITY:
        /* Command fourteen supplies a full dword, unlike the two
           commands that point to an actor's 16-bit identifier. */
        player_test(g_ecx);
        if (g_ecx) {
            g_eax=routersvc_word(PC_PLAYER_ACTORS);
            g_edx=routersvc_half(g_eax+PC_ACTOR_NUMBER);
            g_eax=routersvc_word(g_ecx);
            player_sub(g_eax,g_edx);
            if (g_eax==g_edx) {
                g_edx=routersvc_word(PC_SESSION);
                routersvc_store(g_edx+PC_SESSION_EVENT,5);
                g_edx=MEM32(f+24);
                ROUTERSVC_INVOKE(f,0x421176,FC_ENTRY(fc_guest_aircraft_method),g_edi,g_esi,g_ecx,g_edx);
                forward=0;
            }
        }
        break;
    case LEAD_MARK: lead_mark(); break;
    case LEAD_COMMON: break;
    }
    if (forward) {
        g_edx=MEM32(f+24);
        ROUTERSVC_INVOKE(f,0x4211ac,FC_ENTRY(fc_guest_aircraft_method),g_edi,g_esi,g_ecx,g_edx);
    }
    relay_end(f);
}

/* Sky Captain. For a patrol decision follow LEAD_TICK through
   fc_guest_recovery to fc_guest_strategy. */
void fc_guest_sky_captain_method(void) {
    MEM32(g_esp-4)=g_esi;
    MEM32(g_esp-8)=g_edi;
    g_esi=MEM32(g_esp+8);
    g_ecx=MEM32(g_esp+12);
    g_edi=MEM32(g_esp+4);
    g_esp-=8;
    g_eax=g_edi-1;
    player_sub(g_eax,13);
    if (g_eax>=14) {
        lead_command(LEAD_COMMON);
        return;
    }
    player_test(0);
    g_edx=lead_method(g_edi);
    FC_SWITCH(0x4211b8+4*g_edx);
    lead_command(g_edx);
}

void fc_guest_resume_sky_captain_method_0(void) { lead_command(LEAD_SIZE); }
void fc_guest_resume_sky_captain_method_1(void) { lead_command(LEAD_INIT); }
void fc_guest_resume_sky_captain_method_2(void) { lead_command(LEAD_TICK); }
void fc_guest_resume_sky_captain_method_3(void) { lead_command(LEAD_RESET); }
void fc_guest_resume_sky_captain_method_4(void) { lead_command(LEAD_PACKET); }
void fc_guest_resume_sky_captain_method_5(void) { lead_command(LEAD_IDENTITY); }
void fc_guest_resume_sky_captain_method_6(void) { lead_command(LEAD_OBJECT); }
void fc_guest_resume_sky_captain_method_7(void) { lead_command(LEAD_MARK); }
void fc_guest_resume_sky_captain_method_8(void) { lead_command(LEAD_COMMON); }

static inline void router_byte_result(void) {
    fc_frame_test32(g_eax,255);
    g_eax&=255;
}

/* bucket_pairs asks method 10 whether to continue. Only a hit in
   fc_guest_contactpair sends method 11. The teleporter saves no registers,
   so its three arguments are two words closer to the top of the frame. */
enum {
    PC_CONTACT_OBJECT=16, PC_CONTACT_OTHER=20, PC_CONTACT_HIT=24,
    PC_CONTACT_CLOCK=0x511ee4
};

/* fc_guest_allowuse takes a filter byte, signed halfword target, other
   actor and player-check request. Keep the high bits in the PC words.
   The last two arguments are pushed at the caller's own read boundaries
   because the actor fields can overlap those slots. */
static void query_actor_use(uint32_t f,uint32_t site,uint32_t filter,uint32_t target) {
    MEM32(f-12)=target;
    MEM32(f-16)=filter;
    routersvc_call(site,FC_ENTRY(fc_guest_allowuse),f-20,4);
}

/* Class 16 handles spinning pickups, contact filtering and reward dispatch. */
enum item_action {
    ITEM_SIZE,
    ITEM_INIT,
    ITEM_TICK,
    ITEM_ALLOW,
    ITEM_HANDLE,
    ITEM_COMMON
};

static enum item_action item_method(uint32_t method) {
    switch (method) {
    case FC_ACTOR_SIZE_METHOD: return ITEM_SIZE;
    case FC_ACTOR_INIT_METHOD: return ITEM_INIT;
    case FC_ACTOR_TICK_METHOD: return ITEM_TICK;
    case FC_ACTOR_QUERY_METHOD: return ITEM_ALLOW;
    case FC_HIT_CONTACT: return ITEM_HANDLE;
    default: return ITEM_COMMON;
    }
}

static void item_allow(uint32_t f) {
    g_ecx=MEM32(f+PC_CONTACT_OTHER);
    uint8_t other_class=routersvc_byte(g_ecx+PC_ACTOR_CLASS);
    fc_frame_cmp8(other_class,FC_CLASS_CAPTAIN);
    g_eax=MEM32(f+PC_CONTACT_OBJECT);
    if (other_class==FC_CLASS_CAPTAIN) {
        uint16_t health=routersvc_half(g_eax+PC_ACTOR_HEALTH);
        fc_frame_cmp16(health,0);
        if (fc_pickup_notifies_captain((int16_t)health)) {
            /* itemnotify does its own range test. End the pair either way. */
            ROUTERSVC_INVOKE(f,0x41e4cd,FC_ENTRY(fc_guest_itemnotify),g_eax,g_ecx);
            router_zero();
            return;
        }
    }
    g_edx=fc_frame_low8(g_edx,routersvc_byte(g_eax+PC_PICKUP_FILTER));
    MEM32(f-4)=0;
    MEM32(f-8)=g_ecx;
    g_ecx=fc_frame_low16(g_ecx,routersvc_half(g_eax+PC_PICKUP_FILTER_VALUE));
    query_actor_use(f,0x41e4ec,g_edx,g_ecx);
    router_byte_result();
}

static void item_update(uint32_t f) {
    g_esi=MEM32(f+16);
    g_eax=routersvc_word(g_esi+212);
    if (!g_eax) return;
    g_edi=g_esi+44;
    uint32_t rate=routersvc_half(g_esi+212);
    uint32_t heading=routersvc_half(g_esi+198)+rate*MEM16(f+20);
    g_eax=fc_frame_low16(g_eax,heading);
    fc_frame_test32(g_eax,4095);
    g_edx=g_eax&=4095;
    MEM32(f-4)=g_edi;
    MEM32(f-8)=0;
    MEM32(f-12)=0;
    MEM32(f-16)=g_edx;
    routersvc_store16(g_esi+198,g_eax);
    routersvc_call(0x41e556,FC_ENTRY(fc_guest_worldbasis),f-20,4);
    g_ecx=routersvc_i16(g_esi+112);
    g_edx=routersvc_word(g_esi+40);
    MEM32(f-4)=g_esi+92;
    g_eax=routersvc_word(g_edx+52);
    player_shift(g_ecx<<4,(g_ecx>>28)&1);
    g_ecx=(g_ecx<<4)+g_eax+8;
    MEM32(f-8)=g_ecx;
    MEM32(f-12)=g_edi;
    routersvc_call(0x41e575,FC_ENTRY(fc_guest_model_point),f-16,3);
    if ((routersvc_byte(g_esi+200)&240) && (routersvc_byte(0x511ee4)&128)) {
        uint32_t attr=routersvc_word(g_esi+36);
        routersvc_store(g_esi+36,attr|0x2000000);
    }
}

static void item_command(enum item_action action) {
    uint32_t f=g_esp;
    switch (action) {
    case ITEM_SIZE: g_eax=216; break;
    case ITEM_INIT:
        g_eax=MEM32(f+24);
        g_ecx=MEM32(f+20);
        g_edx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x41e4a8,FC_ENTRY(fc_guest_iteminit),g_edx,g_ecx,g_eax);
        router_zero();
        break;
    case ITEM_ALLOW:
        item_allow(f);
        break;
    case ITEM_HANDLE:
        /* Recheck the full ID before itemapply resolves a player or
           proxy and tests the pickup's own extents. */
        g_eax=MEM32(f+PC_CONTACT_OBJECT);
        player_test(g_ecx=routersvc_word(g_eax+PC_ACTOR_ID));
        if (g_ecx) {
            g_ecx=MEM32(f+PC_CONTACT_OTHER);
            ROUTERSVC_INVOKE(f,0x41e511,FC_ENTRY(fc_guest_itemapply),g_eax,g_ecx);
        } else router_zero();
        break;
    case ITEM_TICK:
        item_update(f);
        router_zero();
        break;
    case ITEM_COMMON:
        g_eax=MEM32(f+20);
        g_edx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x41e5ac,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_edx,g_eax,MEM32(f+24));
        break;
    }
    relay_end(f);
}

void fc_guest_pickup_method(void) {
    g_ecx=MEM32(g_esp+4);
    MEM32(g_esp-4)=g_esi;
    MEM32(g_esp-8)=g_edi;
    g_esp-=8;
    g_eax=g_ecx-1;
    player_sub(g_eax,10);
    if (g_eax>10) {
        item_command(ITEM_COMMON);
        return;
    }
    player_test(0);
    g_edx=item_method(g_ecx);
    FC_SWITCH(0x41e5b8+4*g_edx);
    item_command(g_edx);
}

void fc_guest_resume_pickup_method_0(void) { item_command(ITEM_SIZE); }
void fc_guest_resume_pickup_method_1(void) { item_command(ITEM_INIT); }
void fc_guest_resume_pickup_method_2(void) { item_command(ITEM_ALLOW); }
void fc_guest_resume_pickup_method_3(void) { item_command(ITEM_HANDLE); }
void fc_guest_resume_pickup_method_4(void) { item_command(ITEM_TICK); }
void fc_guest_resume_pickup_method_5(void) { item_command(ITEM_COMMON); }

/* Class 32 grants resources. Eligibility and a successful grant are separate events. */
enum pad_action {
    PAD_SIZE,
    PAD_INIT,
    PAD_ALLOW,
    PAD_DRAW,
    PAD_TICK,
    PAD_COMMON
};

static uint32_t pad_eligibility(uint32_t f) {
    g_esi=MEM32(f+PC_CONTACT_OBJECT);
    uint8_t mode=routersvc_byte(g_esi+PC_GRANT_MODE);
    g_eax=fc_frame_low8(g_eax,mode);
    enum FcContactQuery query=fc_pad_query(mode);
    if (query==FC_NO_USE_QUERY) {
        fc_frame_test8(mode,mode);
        return 0;
    }
    g_edi=MEM32(f+PC_CONTACT_OTHER);
    g_edx=fc_frame_low16(g_edx,routersvc_half(g_esi+PC_GRANT_VALUE));
    g_ecx=query==FC_QUERY_ACTOR_AND_PLAYERS;
    fc_frame_cmp8(mode,FC_GRANT_READY);
    g_eax=fc_frame_low8(g_eax,routersvc_byte(g_esi+PC_GRANT_FILTER));
    MEM32(f-4)=g_ecx;
    MEM32(f-8)=g_edi;
    query_actor_use(f,0x41ec1f,g_eax,g_edx);
    fc_frame_test8(g_eax,g_eax);
    return g_eax;
}

static int pad_draw(uint32_t f) {
    uint32_t state=routersvc_byte(g_esi+189);
    if (state!=2 && state!=5) {
        fc_frame_cmp8(state,5);
        return 0;
    }
    uint32_t flags=routersvc_byte(g_esi+36);
    if (flags&32) {
        router_zero();
        return 1;
    }
    fc_frame_test8(flags,32);
    g_edx=MEM32(f+24);
    g_eax=MEM32(f+20);
    ROUTERSVC_INVOKE(f,0x41ec5d,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_esi,g_eax,g_edx);

    /* The additional draw uses argument three for the attribute packet. */
    g_eax=fc_frame_low8(g_eax,routersvc_byte(g_esi+180));
    MEM32(f+20)=0;
    if (g_eax&240) {
        g_eax=fc_frame_low8(g_eax,routersvc_byte(0x511ee4));
        if (g_eax&128) MEM32(f+20)=0x2000000;
    }
    g_ecx=f+20;
    player_add(g_esi,212);
    g_esi+=212;
    ROUTERSVC_INVOKE(f,0x41ec96,FC_ENTRY(fc_guest_admitmodel),g_esi,g_ecx,1);
    router_byte_result();
    return 1;
}

static void pad_command(enum pad_action action) {
    uint32_t f=g_esp;
    switch (action) {
    case PAD_SIZE: g_eax=308; break;
    case PAD_INIT:
        g_eax=MEM32(f+24);
        g_ecx=MEM32(f+20);
        g_edx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x41ebe4,FC_ENTRY(fc_guest_triggerbind),g_edx,g_ecx,g_eax);
        router_zero();
        break;
    case PAD_ALLOW: {
        FcPadResult result=fc_pad_result(pad_eligibility(f));
        /* capturegrant rechecks mode and distance before opening the pad
           or starting its timer. triggerstep applies the award on a tick. */
        if (result.try_grant) ROUTERSVC_INVOKE(f,0x41ec2d,FC_ENTRY(fc_guest_capturegrant),g_esi,g_edi);
        g_eax=result.pair_result;
        break;
    }
    case PAD_TICK:
        g_edx=MEM32(f+20);
        g_eax=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x41ecb5,FC_ENTRY(fc_guest_triggerstep),g_eax,g_edx);
        break;
    case PAD_DRAW:
        if (pad_draw(f)) break;
        /* fall through */
    case PAD_COMMON:
        g_edx=MEM32(f+24);
        g_eax=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x41eccc,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_esi,g_eax,g_edx);
        break;
    }
    relay_end(f);
}

void fc_guest_supply_pad_method(void) {
    static const enum pad_action routes[]={PAD_SIZE,PAD_INIT,PAD_DRAW,PAD_COMMON,PAD_COMMON,
                                 PAD_TICK,PAD_COMMON,PAD_COMMON,PAD_COMMON,PAD_ALLOW};
    relay_enter();
    player_sub(g_eax,9);
    if (g_eax<10) FC_SWITCH(0x41ecd8+4*g_eax);
    pad_command(g_eax<10?routes[g_eax]:PAD_COMMON);
}

void fc_guest_resume_supply_pad_method_0(void) { pad_command(PAD_SIZE); }
void fc_guest_resume_supply_pad_method_1(void) { pad_command(PAD_INIT); }
void fc_guest_resume_supply_pad_method_2(void) { pad_command(PAD_ALLOW); }
void fc_guest_resume_supply_pad_method_3(void) { pad_command(PAD_DRAW); }
void fc_guest_resume_supply_pad_method_4(void) { pad_command(PAD_TICK); }
void fc_guest_resume_supply_pad_method_5(void) { pad_command(PAD_COMMON); }

/* Class 29. Method 10 asks whether the other actor can use this teleporter.
   Method 11 receives the contact and relocates its subject. */
enum {
    PC_TELEPORT_ARG_OBJECT=8, PC_TELEPORT_ARG_REQUEST=12, /* initialization */
    PC_TELEPORT_ARG_OTHER=12, PC_TELEPORT_ARG_HIT=16     /* contact */
};

enum teleport_action {
    TELEPORT_SIZE,
    TELEPORT_INIT,
    TELEPORT_EMPTY,
    TELEPORT_QUERY,
    TELEPORT_CONTACT,
    TELEPORT_EMPTY_AFTER_CONTACT,
    TELEPORT_COMMON
};

static enum teleport_action teleport_action_for_method(uint32_t method) {
    switch (method) {
    case FC_ACTOR_SIZE_METHOD: return TELEPORT_SIZE;
    case FC_ACTOR_INIT_METHOD: return TELEPORT_INIT;
    case FC_ACTOR_QUERY_METHOD: return TELEPORT_QUERY;
    case FC_HIT_CONTACT: return TELEPORT_CONTACT;
    default: return method<FC_ACTOR_QUERY_METHOD ? TELEPORT_EMPTY : TELEPORT_EMPTY_AFTER_CONTACT;
    }
}

static void teleport_query(uint32_t f) {
    MEM32(f-4)=0;
    MEM32(f-8)=MEM32(f+PC_TELEPORT_ARG_OTHER);
    g_eax=MEM32(f+PC_TELEPORT_ARG_OBJECT);
    g_ecx=fc_frame_low16(g_ecx,routersvc_half(g_eax+PC_TELEPORT_FILTER_VALUE));
    g_edx=fc_frame_low8(g_edx,routersvc_byte(g_eax+PC_TELEPORT_FILTER));
    query_actor_use(f,0x41f283,g_edx,g_ecx);
    /* This frame reuses the other actor's low byte. Reload the whole
       word before masking so the saved flags see its original high bits. */
    MEM8(f+PC_TELEPORT_ARG_OTHER)=(uint8_t)g_eax;
    g_eax=MEM32(f+PC_TELEPORT_ARG_OTHER);
    router_byte_result();
}

static void teleport_command(enum teleport_action action) {
    uint32_t f=g_esp;
    switch (action) {
    case TELEPORT_SIZE: g_eax=PC_TELEPORT_BYTES; break;
    case TELEPORT_INIT:
        g_eax=MEM32(f+16);
        g_ecx=MEM32(f+PC_TELEPORT_ARG_REQUEST);
        g_edx=MEM32(f+PC_TELEPORT_ARG_OBJECT);
        ROUTERSVC_INVOKE(f,0x41f260,FC_ENTRY(fc_guest_teleport_init),g_edx,g_ecx,g_eax);
        break;
    case TELEPORT_QUERY:
        teleport_query(f);
        break;
    case TELEPORT_CONTACT:
        /* Use the fresh pair and hit packet without repeating the query. */
        g_eax=MEM32(f+PC_TELEPORT_ARG_HIT);
        g_ecx=MEM32(f+PC_TELEPORT_ARG_OTHER);
        g_edx=MEM32(f+PC_TELEPORT_ARG_OBJECT);
        ROUTERSVC_INVOKE(f,0x41f2a8,FC_ENTRY(fc_guest_teleport_contact),g_edx,g_ecx,g_eax);
        break;
    case TELEPORT_EMPTY:
    case TELEPORT_EMPTY_AFTER_CONTACT: router_zero(); break;
    case TELEPORT_COMMON:
        g_edx=MEM32(f+12);
        g_eax=MEM32(f+PC_TELEPORT_ARG_OBJECT);
        ROUTERSVC_INVOKE(f,0x41f2c4,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_eax,g_edx,MEM32(f+16));
        break;
    }
    g_esp=f+4;
}

void fc_guest_teleport_method(void) {
    g_ecx=MEM32(g_esp+4);
    g_eax=g_ecx-1;
    player_sub(g_eax,12);
    /* The common handler is reached by the range check alone. */
    if (g_eax>12) {
        teleport_command(TELEPORT_COMMON);
        return;
    }
    player_test(0);
    g_edx=teleport_action_for_method(g_ecx);
    FC_SWITCH(0x41f2d0+4*g_edx);
    teleport_command(g_edx);
}

void fc_guest_resume_teleport_method_0(void) { teleport_command(TELEPORT_SIZE); }
void fc_guest_resume_teleport_method_1(void) { teleport_command(TELEPORT_INIT); }
void fc_guest_resume_teleport_method_2(void) { teleport_command(TELEPORT_QUERY); }
void fc_guest_resume_teleport_method_3(void) { teleport_command(TELEPORT_CONTACT); }
void fc_guest_resume_teleport_method_4(void) { teleport_command(TELEPORT_EMPTY); }
void fc_guest_resume_teleport_method_5(void) { teleport_command(TELEPORT_COMMON); }

/* Classes 14 and 38 share a contact trigger. Only 38 runs the extra contact test. */
enum TriggerAction {
    TRIGGER_SIZE,
    TRIGGER_INIT,
    TRIGGER_ALLOW,
    TRIGGER_HANDLE,
    TRIGGER_TICK,
    TRIGGER_EMPTY
};

static void trigger_eligibility(uint32_t f,uint8_t flags,enum FcContactQuery query) {
    g_edi=MEM32(f+PC_CONTACT_OTHER);
    g_ecx=fc_frame_low8(g_ecx,routersvc_byte(g_esi+PC_TRIGGER_FILTER));
    /* Preserve the shifted flags and the high bytes of the request.
       On a resumed call the direct comparison can read that whole word. */
    fc_frame_test8(flags>>2,1);
    g_eax=fc_frame_low8(g_eax,query==FC_QUERY_ACTOR_AND_PLAYERS);
    MEM32(f-4)=g_eax;
    g_eax=fc_frame_low16(g_eax,routersvc_half(g_esi+PC_TRIGGER_VALUE));
    MEM32(f-8)=g_edi;
    query_actor_use(f,0x41f528,g_ecx,g_eax);
    router_byte_result();
}

static void trigger_allow(uint32_t f) {
    g_esi=MEM32(f+PC_CONTACT_OBJECT);
    uint8_t flags=routersvc_byte(g_esi+PC_TRIGGER_FLAGS);
    enum FcContactQuery query=fc_trigger_query(flags);
    if (query==FC_NO_USE_QUERY) {
        router_zero();
        return;
    }
    trigger_eligibility(f,flags,query);
    if (g_eax && routersvc_byte(g_esi+PC_ACTOR_CLASS)==FC_TRIGGER_ATTACHED) {
        fc_frame_cmp8(FC_TRIGGER_ATTACHED,FC_TRIGGER_ATTACHED);
        ROUTERSVC_INVOKE(f,0x41f53f,FC_ENTRY(fc_guest_attached_trigger_overlaps_actor),g_esi,g_edi);
    }
    /* The attached trigger test supplies a full result. Check the activation
       time after it returns, then reread flags only on a matching tick. */
    player_test(g_eax);
    if (!g_eax) return;
    g_edx=routersvc_word(g_esi+PC_TRIGGER_LAST_TIME);
    g_ecx=routersvc_word(PC_CONTACT_CLOCK);
    player_sub(g_edx,g_ecx);
    if (g_edx!=g_ecx) return;
    uint8_t current=routersvc_byte(g_esi+PC_TRIGGER_FLAGS);
    fc_frame_test8(current,FC_TRIGGER_ONCE_PER_TICK);
    g_eax=fc_trigger_same_tick(g_eax,current);
    if (!g_eax) player_test(0);
}

static void trigger_command(enum TriggerAction action) {
    uint32_t f=g_esp;
    switch (action) {
    case TRIGGER_SIZE: g_eax=184; break;
    case TRIGGER_INIT:
        g_eax=MEM32(f+24);
        g_ecx=MEM32(f+20);
        g_edx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x41f4f0,FC_ENTRY(fc_guest_triggerinit),g_edx,g_ecx,g_eax);
        break;
    case TRIGGER_ALLOW:
        trigger_allow(f);
        break;
    case TRIGGER_HANDLE:
        /* commandcontact stamps this tick before applying the effects. */
        g_eax=MEM32(f+PC_CONTACT_HIT);
        g_ecx=MEM32(f+PC_CONTACT_OTHER);
        g_edx=MEM32(f+PC_CONTACT_OBJECT);
        ROUTERSVC_INVOKE(f,0x41f578,FC_ENTRY(fc_guest_commandcontact),g_edx,g_ecx,g_eax);
        break;
    case TRIGGER_TICK:
        g_esi=MEM32(f+16);
        g_eax=fc_frame_low8(g_eax,routersvc_byte(g_esi+PC_ACTOR_INBOX));
        if ((uint8_t)g_eax) {
            fc_frame_test8(g_eax,g_eax);
            ROUTERSVC_INVOKE(f,0x41f58f,FC_ENTRY(fc_guest_actorcommands),g_esi);
        }
        if (routersvc_byte(g_esi+PC_ACTOR_CLASS)==FC_TRIGGER_ATTACHED) {
            fc_frame_cmp8(FC_TRIGGER_ATTACHED,FC_TRIGGER_ATTACHED);
            ROUTERSVC_INVOKE(f,0x41f59e,FC_ENTRY(fc_guest_follow_trigger_carrier),g_esi);
        }
        router_zero();
        break;
    case TRIGGER_EMPTY: router_zero(); break;
    }
    relay_end(f);
}

/* Classes 14 and 38 share the trigger. Class 38 also follows a carrier
   and checks contact in its local frame. For a La Cantina purchase, follow
   fc_guest_commandcontact to the mission request. The class 32
   supply pad uses fc_guest_supply_pad_method separately. */
void fc_guest_contact_trigger_method(void) {
    /* Method numbers start at 1. Unhandled entries here return zero. */
    static const enum TriggerAction routes[]={
        TRIGGER_SIZE,TRIGGER_INIT,TRIGGER_EMPTY,TRIGGER_EMPTY,TRIGGER_EMPTY,
        TRIGGER_TICK,TRIGGER_EMPTY,TRIGGER_EMPTY,TRIGGER_EMPTY,TRIGGER_ALLOW,
        TRIGGER_HANDLE,TRIGGER_EMPTY,TRIGGER_EMPTY
    };
    g_ecx=MEM32(g_esp+4);
    MEM32(g_esp-4)=g_esi;
    MEM32(g_esp-8)=g_edi;
    g_esp-=8;
    g_eax=g_ecx-1;
    player_sub(g_eax,12);
    if (g_eax>12) {
        uint32_t f=g_esp;
        g_edx=MEM32(f+20);
        g_eax=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x41f5c0,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_eax,g_edx,MEM32(f+24));
        relay_end(f);
    } else {
        FC_SWITCH(0x41f5cc+4*g_eax);
        trigger_command(routes[g_eax]);
    }
}

void fc_guest_resume_contact_trigger_method_0(void) { trigger_command(TRIGGER_SIZE); }
void fc_guest_resume_contact_trigger_method_1(void) { trigger_command(TRIGGER_INIT); }
void fc_guest_resume_contact_trigger_method_2(void) { trigger_command(TRIGGER_ALLOW); }
void fc_guest_resume_contact_trigger_method_3(void) { trigger_command(TRIGGER_HANDLE); }
void fc_guest_resume_contact_trigger_method_4(void) { trigger_command(TRIGGER_TICK); }
void fc_guest_resume_contact_trigger_method_5(void) { trigger_command(TRIGGER_EMPTY); }

/* Moving and fixed supports use the same slots. They differ in the
   work they perform for a tick and a contact. */
enum support_action {
    SUPPORT_SIZE, SUPPORT_INIT, SUPPORT_UNLINK, SUPPORT_TICK, SUPPORT_CONTACT, SUPPORT_COMMON
};
static enum support_action support_method(uint32_t method) {
    switch (method) {
    case FC_ACTOR_SIZE_METHOD: return SUPPORT_SIZE;
    case FC_ACTOR_INIT_METHOD: return SUPPORT_INIT;
    case FC_ACTOR_RELEASE_METHOD: return SUPPORT_UNLINK;
    case FC_ACTOR_TICK_METHOD: return SUPPORT_TICK;
    case FC_HIT_CONTACT: return SUPPORT_CONTACT;
    default: return SUPPORT_COMMON;
    }
}

/* Class 10 controls a moving support. Remove its registration before common cleanup. */
enum device_action {
    DEVICE_SIZE,
    DEVICE_INIT,
    DEVICE_UNLINK,
    DEVICE_COUNT,
    DEVICE_TICK,
    DEVICE_COMMON
};

static void device_command(enum device_action action) {
    uint32_t f=g_esp;
    switch (action) {
    case DEVICE_SIZE: g_eax=208; break;
    case DEVICE_INIT:
        g_edx=MEM32(f+24);
        g_eax=MEM32(f+20);
        g_ecx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x430218,FC_ENTRY(fc_guest_deviceinit),g_ecx,g_eax,g_edx);
        router_zero();
        break;
    case DEVICE_UNLINK:
        g_edi=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x43022a,FC_ENTRY(fc_guest_floorunlink),g_edi);
        g_edx=MEM32(f+24);
        g_eax=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x43023e,FC_ENTRY(fc_guest_common_actor_method),g_esi,g_edi,g_eax,g_edx);
        router_zero();
        break;
    case DEVICE_COUNT: {
        g_eax=MEM32(f+16);
        uint32_t n=routersvc_half(g_eax+196);
        fc_frame_cmp16(n,20);
        if ((int16_t)n<20) {
            g_ecx=fc_frame_low16(g_ecx,n);
            player_flags(FK_INC,g_ecx,1,n<20);
            routersvc_store16(g_eax+196,n+1);
        }
        g_ecx=MEM32(f+24);
        g_edx=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x430270,FC_ENTRY(fc_guest_common_actor_method),g_esi,g_eax,g_edx,g_ecx);
        router_zero();
        break;
    }
    case DEVICE_TICK:
        g_eax=MEM32(f+20);
        g_ecx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x430287,FC_ENTRY(fc_guest_liftstep),g_ecx,g_eax);
        break;
    case DEVICE_COMMON:
        g_edx=MEM32(f+24);
        g_eax=MEM32(f+20);
        g_ecx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x4302a2,FC_ENTRY(fc_guest_common_actor_method),g_esi,g_ecx,g_eax,g_edx);
        break;
    }
    relay_end(f);
}

void fc_guest_moving_support_method(void) {
    static const enum device_action routes[]={DEVICE_SIZE,DEVICE_INIT,DEVICE_UNLINK,DEVICE_TICK,DEVICE_COUNT,DEVICE_COMMON};
    MEM32(g_esp-4)=g_esi;
    MEM32(g_esp-8)=g_edi;
    g_esi=MEM32(g_esp+4);
    g_esp-=8;
    g_eax=g_esi-1;
    player_sub(g_eax,10);
    if (g_eax>10) {
        device_command(DEVICE_COMMON);
        return;
    }
    player_test(0);
    g_ecx=support_method(g_esi);
    FC_SWITCH(0x4302b0+4*g_ecx);
    device_command(routes[g_ecx]);
}

void fc_guest_resume_moving_support_method_0(void) { device_command(DEVICE_SIZE); }
void fc_guest_resume_moving_support_method_1(void) { device_command(DEVICE_INIT); }
void fc_guest_resume_moving_support_method_2(void) { device_command(DEVICE_UNLINK); }
void fc_guest_resume_moving_support_method_3(void) { device_command(DEVICE_COUNT); }
void fc_guest_resume_moving_support_method_4(void) { device_command(DEVICE_TICK); }
void fc_guest_resume_moving_support_method_5(void) { device_command(DEVICE_COMMON); }

/* Class 12 places and registers a fixed support using its authored transform. */
enum platform_action {
    PLATFORM_SIZE,
    PLATFORM_INIT,
    PLATFORM_UNLINK,
    PLATFORM_CONTACT,
    PLATFORM_IDLE,
    PLATFORM_COMMON
};

static void platform_init(uint32_t f) {
    g_edx=MEM32(f+28);
    g_edi=MEM32(f+24);
    g_esi=MEM32(f+20);
    ROUTERSVC_INVOKE(f,0x43084c,FC_ENTRY(fc_guest_common_actor_method),2,g_esi,g_edi,g_edx);
    g_edi=routersvc_word(g_edi+8);
    g_ebx=g_esi+44;
    g_eax=routersvc_i16(g_edi+38);
    g_ecx=routersvc_i16(g_edi+36);
    ROUTERSVC_INVOKE(f,0x430867,FC_ENTRY(fc_guest_worldbasis),g_ecx,g_eax,0,g_ebx);
    g_edx=g_esi+80;
    ROUTERSVC_INVOKE(f,0x430879,FC_ENTRY(fc_guest_floorquery),g_edx,0,0,0);
    g_ecx=routersvc_i16(g_edi+40)<<4;
    g_eax+=g_ecx;
    routersvc_store(g_esi+84,g_eax);
    /* Registration inherits the upper 24 bits of the final height. */
    g_eax=fc_frame_low8(g_eax,routersvc_byte(g_edi+42));
    MEM32(f-4)=g_eax;
    MEM32(f-8)=g_esi;
    routersvc_store8(g_esi+160,g_eax);
    routersvc_call(0x430898,FC_ENTRY(fc_guest_platformregister),f-12,2);
    g_eax=routersvc_i16(g_esi+112);
    g_ecx=routersvc_word(g_esi+40);
    MEM32(f-4)=g_esi+92;
    g_edx=routersvc_word(g_ecx+52);
    player_shift(g_eax<<4,(g_eax>>28)&1);
    g_eax=(g_eax<<4)+g_edx+8;
    MEM32(f-8)=g_eax;
    MEM32(f-12)=g_ebx;
    routersvc_call(0x4308b7,FC_ENTRY(fc_guest_model_point),f-16,3);
}

static void platform_command(enum platform_action action) {
    uint32_t f=g_esp;
    switch (action) {
    case PLATFORM_SIZE: g_eax=164; break;
    case PLATFORM_INIT:
        platform_init(f);
        router_zero();
        break;
    case PLATFORM_UNLINK:
        g_edi=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x4308ca,FC_ENTRY(fc_guest_floorunlink),g_edi);
        g_ecx=MEM32(f+28);
        g_edx=MEM32(f+24);
        ROUTERSVC_INVOKE(f,0x4308de,FC_ENTRY(fc_guest_common_actor_method),g_esi,g_edi,g_edx,g_ecx);
        router_zero();
        break;
    case PLATFORM_CONTACT:
    case PLATFORM_COMMON:
        g_eax=MEM32(f+28);
        g_ecx=MEM32(f+24);
        g_edx=MEM32(f+20);
        ROUTERSVC_INVOKE(f,action==PLATFORM_CONTACT?0x4308fc:0x430920,
                         FC_ENTRY(fc_guest_common_actor_method),g_esi,g_edx,g_ecx,g_eax);
        if (action==PLATFORM_CONTACT) router_zero();
        break;
    case PLATFORM_IDLE: router_zero(); break;
    }
    router_command_end(f);
    g_esp=f+16;
}

void fc_guest_fixed_support_method(void) {
    static const enum platform_action routes[]={PLATFORM_SIZE,PLATFORM_INIT,PLATFORM_UNLINK,
                                 PLATFORM_IDLE,PLATFORM_CONTACT,PLATFORM_COMMON};
    fc_frame_save_ebx_esi_edi(g_esp);
    g_esi=MEM32(g_esp+4);
    g_esp-=12;
    g_eax=g_esi-1;
    player_sub(g_eax,10);
    if (g_eax>10) {
        platform_command(PLATFORM_COMMON);
        return;
    }
    player_test(0);
    g_ecx=support_method(g_esi);
    FC_SWITCH(0x43092c+4*g_ecx);
    platform_command(routes[g_ecx]);
}

void fc_guest_resume_fixed_support_method_0(void) { platform_command(PLATFORM_SIZE); }
void fc_guest_resume_fixed_support_method_1(void) { platform_command(PLATFORM_INIT); }
void fc_guest_resume_fixed_support_method_2(void) { platform_command(PLATFORM_UNLINK); }
void fc_guest_resume_fixed_support_method_3(void) { platform_command(PLATFORM_CONTACT); }
void fc_guest_resume_fixed_support_method_4(void) { platform_command(PLATFORM_IDLE); }
void fc_guest_resume_fixed_support_method_5(void) { platform_command(PLATFORM_COMMON); }

/* Class 34 controls a video surface. Rendering and lifetime remain separate services. */
enum signal_action {
    SIGNAL_SIZE,
    SIGNAL_INIT,
    SIGNAL_DRAW,
    SIGNAL_TICK,
    SIGNAL_EMPTY,
    SIGNAL_COMMON
};

static void signal_command(enum signal_action action) {
    uint32_t f=g_esp;
    switch (action) {
    case SIGNAL_SIZE: g_eax=288; break;
    case SIGNAL_INIT:
        g_edx=MEM32(f+12);
        g_eax=MEM32(f+8);
        ROUTERSVC_INVOKE(f,0x4309b9,FC_ENTRY(fc_guest_gridinit),g_ecx,g_eax,g_edx,MEM32(f+16));
        break;
    case SIGNAL_DRAW:
        g_eax=MEM32(f+8);
        if (routersvc_byte(g_eax+160)&1) {
            uint32_t flags=routersvc_byte(g_eax+36);
            if (!(flags&32)) {
                fc_frame_test8(flags,32);
                ROUTERSVC_INVOKE(f,0x4309d6,FC_ENTRY(fc_guest_drawvideo),g_eax);
                g_eax=1;
                break;
            }
        }
        router_zero();
        break;
    case SIGNAL_TICK:
        g_eax=MEM32(f+8);
        {
            uint32_t active=routersvc_byte(g_eax+160);
            if (active&1) {
                fc_frame_test8(active,1);
                g_ecx=MEM32(f+12);
                ROUTERSVC_INVOKE(f,0x4309f7,FC_ENTRY(fc_guest_signaltick),g_eax,g_ecx);
            }
        }
        router_zero();
        break;
    case SIGNAL_EMPTY: router_zero(); break;
    case SIGNAL_COMMON:
        g_eax=MEM32(f+12);
        g_edx=MEM32(f+8);
        ROUTERSVC_INVOKE(f,0x430a15,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_edx,g_eax,MEM32(f+16));
        break;
    }
    g_esp=f+4;
}

void fc_guest_video_surface_method(void) {
    static const enum signal_action routes[]={SIGNAL_SIZE,SIGNAL_INIT,SIGNAL_DRAW,SIGNAL_EMPTY,SIGNAL_EMPTY,
                                 SIGNAL_TICK,SIGNAL_EMPTY,SIGNAL_EMPTY,SIGNAL_EMPTY,SIGNAL_EMPTY,
                                 SIGNAL_EMPTY,SIGNAL_COMMON,SIGNAL_EMPTY,SIGNAL_EMPTY};
    g_ecx=MEM32(g_esp+4);
    g_eax=g_ecx-1;
    player_sub(g_eax,13);
    if (g_eax<14) FC_SWITCH(0x430a20+4*g_eax);
    signal_command(g_eax<14?routes[g_eax]:SIGNAL_COMMON);
}

void fc_guest_resume_video_surface_method_0(void) { signal_command(SIGNAL_SIZE); }
void fc_guest_resume_video_surface_method_1(void) { signal_command(SIGNAL_INIT); }
void fc_guest_resume_video_surface_method_2(void) { signal_command(SIGNAL_DRAW); }
void fc_guest_resume_video_surface_method_3(void) { signal_command(SIGNAL_TICK); }
void fc_guest_resume_video_surface_method_4(void) { signal_command(SIGNAL_EMPTY); }
void fc_guest_resume_video_surface_method_5(void) { signal_command(SIGNAL_COMMON); }

/* Class 35 manages per-player map markers. */
enum marker_action {
    MARKER_SIZE,
    MARKER_INIT,
    MARKER_EMPTY,
    MARKER_STOP,
    MARKER_TICK,
    MARKER_EMPTY_CONTACT,
    MARKER_EMPTY_IMPACT,
    MARKER_COMMON
};

static enum marker_action marker_method(uint32_t method) {
    switch (method) {
    case FC_ACTOR_SIZE_METHOD: return MARKER_SIZE;
    case FC_ACTOR_INIT_METHOD: return MARKER_INIT;
    case FC_ACTOR_DRAW_METHOD:
    case FC_ACTOR_DEATH_METHOD: return MARKER_EMPTY;
    case FC_ACTOR_RELEASE_METHOD: return MARKER_STOP;
    case FC_ACTOR_TICK_METHOD: return MARKER_TICK;
    case 12: return MARKER_COMMON;
    default: return method<=FC_HIT_CONTACT ? MARKER_EMPTY_CONTACT : MARKER_EMPTY_IMPACT;
    }
}

static void marker_command(enum marker_action action) {
    uint32_t f=g_esp;
    switch (action) {
    case MARKER_SIZE: g_eax=208; break;
    case MARKER_INIT:
    case MARKER_COMMON:
        g_edx=MEM32(f+16);
        g_eax=MEM32(f+12);
        if (action==MARKER_INIT)
            ROUTERSVC_INVOKE(f,0x430ea7,FC_ENTRY(fc_guest_markerinit),g_ecx,g_eax,g_edx,MEM32(f+20));
        else
            ROUTERSVC_INVOKE(f,0x430f11,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_eax,g_edx,MEM32(f+20));
        break;
    case MARKER_TICK:
        /* Service the pending event before checking the live flag.
           Either, both or neither callback may be needed. */
        g_esi=MEM32(f+12);
        g_eax=fc_frame_low8(g_eax,routersvc_byte(g_esi+161));
        if ((uint8_t)g_eax) {
            fc_frame_test8(g_eax,g_eax);
            ROUTERSVC_INVOKE(f,0x430ec0,FC_ENTRY(fc_guest_screenbind),g_esi);
            routersvc_store8(g_esi+161,0);
        }
        g_eax=fc_frame_low8(g_eax,routersvc_byte(g_esi+12));
        if ((uint8_t)g_eax) {
            fc_frame_test8(g_eax,g_eax);
            ROUTERSVC_INVOKE(f,0x430ed7,FC_ENTRY(fc_guest_screenqueue),g_esi);
        }
        router_zero();
        break;
    case MARKER_EMPTY:
    case MARKER_EMPTY_CONTACT:
    case MARKER_EMPTY_IMPACT: router_zero(); break;
    case MARKER_STOP:
        g_eax=MEM32(f+16);
        g_edx=MEM32(f+12);
        ROUTERSVC_INVOKE(f,0x430ef7,FC_ENTRY(fc_guest_screendetach),g_ecx,g_edx,g_eax,MEM32(f+20));
        break;
    }
    g_esi=MEM32(f);
    g_esp=f+8;
}

void fc_guest_map_marker_method(void) {
    g_ecx=MEM32(g_esp+4);
#ifdef FC_DESKTOP_PLAYER
    if (g_ecx==FC_ACTOR_TICK_METHOD) fc_session_marker_tick(MEM32(g_esp+8));
#endif
    MEM32(g_esp-4)=g_esi;
    g_esp-=4;
    g_eax=g_ecx-1;
    player_sub(g_eax,13);
    if (g_eax>=14) {
        marker_command(MARKER_COMMON);
        return;
    }
    player_test(0);
    g_edx=marker_method(g_ecx);
    FC_SWITCH(0x430f1c+4*g_edx);
    marker_command(g_edx);
}

void fc_guest_resume_map_marker_method_0(void) { marker_command(MARKER_SIZE); }
void fc_guest_resume_map_marker_method_1(void) { marker_command(MARKER_INIT); }
void fc_guest_resume_map_marker_method_2(void) { marker_command(MARKER_TICK); }
void fc_guest_resume_map_marker_method_3(void) { marker_command(MARKER_EMPTY); }
void fc_guest_resume_map_marker_method_4(void) { marker_command(MARKER_STOP); }
void fc_guest_resume_map_marker_method_5(void) { marker_command(MARKER_COMMON); }

/* Only a live squad searches a signed span for the first matching part.
   Other classes clear the single slot without checking its contents. */
static void part_unlink(void) {
    g_edi=routersvc_word(g_esi+PC_HINGE_PARENT);
    if (routersvc_byte(g_edi+PC_ACTOR_CLASS)!=FC_CLASS_SQUAD) {
        routersvc_store(g_edi+PC_ACTOR_PARTS,0);
        return;
    }
    if (!routersvc_word(g_edi+PC_ACTOR_ID)) return;
    g_edx=routersvc_i8(g_edi+PC_SQUAD_PART_COUNT);
    for (int32_t i=0;fc_squad_in_span(i,(int8_t)g_edx);++i) {
        uint32_t slot=g_edi+PC_ACTOR_PARTS+4*(uint32_t)i;
        if (routersvc_word(slot)==g_esi) {
            routersvc_store(slot,0);
            break;
        }
    }
}

static void part_owner(uint32_t f) {
    g_eax=routersvc_word(g_esi+PC_HINGE_PARENT);
    uint32_t type=routersvc_byte(g_eax+PC_ACTOR_CLASS);
    g_ecx=fc_frame_low8(g_ecx,type);
    enum FcActorHandler target=fc_part_owner((uint8_t)type);
    if (target!=FC_ACTOR_NONE) {
        fc_frame_cmp8(type,type);
        g_ecx=MEM32(f+28);
        g_edx=MEM32(f+24);
        if (target==FC_ACTOR_CARRIER)
            ROUTERSVC_INVOKE(f,0x4254e3,FC_ENTRY(fc_guest_single_part_owner_method),g_ebx,g_eax,g_edx,g_ecx);
        else
            ROUTERSVC_INVOKE(f,0x4254c9,FC_ENTRY(fc_guest_multi_part_owner_method),g_ebx,g_eax,g_edx,g_ecx);
    }
    router_zero();
}

static void part_command(enum FcPartAction action) {
    uint32_t f=g_esp;
    int common=0;
    switch (action) {
    case FC_PART_SIZE: g_eax=240; break;
    case FC_PART_INIT:
        g_eax=MEM32(f+28);
        g_ecx=MEM32(f+24);
        g_edx=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x4253f6,FC_ENTRY(fc_guest_initsocket),g_edx,g_ecx,g_eax);
        router_zero();
        break;
    case FC_PART_DIFFERENT:
        g_edx=routersvc_word(MEM32(f+20)+PC_HINGE_PARENT);
        g_ecx=MEM32(f+24);
        player_sub(g_edx,g_ecx);
        g_eax=g_edx!=g_ecx;
        break;
    case FC_PART_RELEASE:
        part_unlink();
        /* A cleared slot can alias the flags or parent pointer.
           Even a skipped unlink reaches the attachment test. */
        /* fall through */
    case FC_PART_AFTER_UNLINK:
    case FC_PART_DAMAGE:
    case FC_PART_CONTACT: {
        uint32_t flags=routersvc_byte(g_esi+PC_HINGE_FLAGS);
        fc_frame_test8(flags,FC_PART_DETACHED);
        switch (fc_part_response(action,(uint8_t)flags)) {
        case FC_PART_MARK_OWNER_DYING:
            g_eax=routersvc_word(g_esi+PC_HINGE_PARENT);
            routersvc_store16(g_eax+PC_ACTOR_HEALTH,UINT16_MAX);
            /* fall through */
        case FC_PART_LOCAL: common=1; break;
        case FC_PART_IGNORE: router_zero(); break;
        case FC_PART_FORWARD: part_owner(f); break;
        }
        break;
    }
    case FC_PART_COMMON: common=1; break;
    case FC_PART_EMPTY: router_zero(); break;
    }
    if (common) {
        g_eax=MEM32(f+28);
        g_ecx=MEM32(f+24);
        ROUTERSVC_INVOKE(f,0x425495,FC_ENTRY(fc_guest_common_actor_method),g_ebx,g_esi,g_ecx,g_eax);
    }
    router_command_end(f);
    g_esp=f+16;
}

/* A carrier owns one part. A squad may have several, and each can detach. */
void fc_guest_compound_part_method(void) {
    fc_frame_save_ebx_esi_edi(g_esp);
    g_ebx=MEM32(g_esp+4);
    g_esi=MEM32(g_esp+8);
    g_esp-=12;
    g_eax=g_ebx-1;
    player_sub(g_eax,13);
    if (g_eax<14) FC_SWITCH(0x4254f4+4*g_eax);
    part_command(fc_linked_methods(g_ebx).part);
}

void fc_guest_resume_compound_part_method_0(void) { part_command(FC_PART_SIZE); }
void fc_guest_resume_compound_part_method_1(void) { part_command(FC_PART_INIT); }
void fc_guest_resume_compound_part_method_2(void) { part_command(FC_PART_DIFFERENT); }
void fc_guest_resume_compound_part_method_3(void) { part_command(FC_PART_DAMAGE); }
void fc_guest_resume_compound_part_method_4(void) { part_command(FC_PART_RELEASE); }
void fc_guest_resume_compound_part_method_5(void) { part_command(FC_PART_AFTER_UNLINK); }
void fc_guest_resume_compound_part_method_6(void) { part_command(FC_PART_COMMON); }
void fc_guest_resume_compound_part_method_7(void) { part_command(FC_PART_CONTACT); }
void fc_guest_resume_compound_part_method_8(void) { part_command(FC_PART_EMPTY); }

/* Class 1 owns player state. Commands 9, 11 and 14 enter different damage paths. */
static void pilot_hit(uint32_t f) {
    g_edi=MEM32(f+20);
    g_esi=MEM32(f+16);
    uint32_t source=routersvc_word(g_edi+PC_PACKET_SOURCE);
    if (source==g_esi) return;
    player_sub(source,g_esi);
    g_ecx=MEM32(f+24);
    ROUTERSVC_INVOKE(f,0x4468c7,FC_ENTRY(fc_guest_common_actor_method),g_eax,g_esi,g_edi,g_ecx);
    FcPlayerPacket packet=fc_pilot_damage_packet((int32_t)g_eax);
    if (!packet.amount) return;

    /* fc_guest_packethit can run a script that replaces the proxy or
       source and changes health. Add the amount back to the live value.
       The common flags, band notification and killer record survive.
       fc_guest_playerhit applies protection and handles co-op sharing. */
    g_ecx=routersvc_word(g_esi+PC_ACTOR_PROXY);
    g_edx=routersvc_word(g_ecx+PC_ACTOR_FLAGS)|packet.proxy_mark;
    routersvc_store(g_ecx+PC_ACTOR_FLAGS,g_edx);
    uint16_t health=(uint16_t)routersvc_half(g_esi+PC_ACTOR_HEALTH);
    routersvc_store16(g_esi+PC_ACTOR_HEALTH,fc_pilot_undo_common_damage(health,packet));
    player_test(g_ecx=routersvc_word(g_edi+PC_PACKET_SOURCE));
    if (g_ecx) {
        g_ecx=routersvc_word(g_ecx+PC_ACTOR_ID);
        ROUTERSVC_INVOKE(f,0x4468f6,FC_ENTRY(fc_guest_playerhit),g_esi,packet.amount,g_ecx);
    } else {
        ROUTERSVC_INVOKE(f,0x446908,FC_ENTRY(fc_guest_playerhit),g_esi,packet.amount,0);
    }
}

static void pilot_command(enum FcPilotAction action) {
    uint32_t f=g_esp;
    switch (action) {
    case FC_PILOT_SIZE: g_eax=244; break;
    case FC_PILOT_INIT:
        g_eax=MEM32(f+24);
        g_ecx=MEM32(f+20);
        g_edx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x446830,FC_ENTRY(fc_guest_pilotinit),g_edx,g_ecx,g_eax);
        router_zero();
        break;
    case FC_PILOT_DIFFERENT: {
        g_ecx=MEM32(f+16);
        g_eax=MEM32(f+20);
        uint32_t other=routersvc_word(g_ecx+PC_ACTOR_SUPPORT);
        if (other!=g_eax) other=routersvc_word(g_ecx+PC_ACTOR_PROXY);
        if (other==g_eax) router_zero();
        else {
            player_sub(other,g_eax);
            g_eax=1;
        }
        break;
    }
    case FC_PILOT_TICK:
        g_eax=MEM32(f+20);
        g_ecx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x44686f,FC_ENTRY(fc_guest_playertick),g_ecx,g_eax);
        break;
    case FC_PILOT_DEATH:
        g_edx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x44687f,FC_ENTRY(fc_guest_playerdeath),g_edx);
        router_zero();
        break;
    case FC_PILOT_RELEASE:
        g_esi=MEM32(f+16);
        player_test(g_eax=routersvc_word(g_esi+PC_ACTOR_PLAYER));
        if (g_eax) {
            ROUTERSVC_INVOKE(f,0x44689b,FC_ENTRY(fc_guest_poolfree),g_eax);
            routersvc_store(g_esi+PC_ACTOR_PLAYER,0);
        }
        router_zero();
        break;
    case FC_PILOT_HIT:
        pilot_hit(f);
        router_zero();
        break;
    case FC_PILOT_EMPTY: router_zero(); break;
    case FC_PILOT_CONTACT:
        g_ecx=MEM32(f+20);
        g_edx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x446927,FC_ENTRY(fc_guest_playerimpact),g_eax,g_edx,g_ecx,MEM32(f+24),0);
        break;
    case FC_PILOT_COMMON:
        g_edx=MEM32(f+20);
        g_ecx=MEM32(f+16);
        ROUTERSVC_INVOKE(f,0x446942,FC_ENTRY(fc_guest_common_actor_method),g_eax,g_ecx,g_edx,MEM32(f+24));
        break;
    }
    relay_end(f);
}

/* Player mech, class 1. Its class 18 proxy uses fc_guest_player_proxy_method.
   See pba_campaign_loss for the release-only callbacks in Crime War. */
void fc_guest_player_mech_method(void) {
    g_eax=MEM32(g_esp+4);
    MEM32(g_esp-4)=g_esi;
    MEM32(g_esp-8)=g_edi;
    g_esp-=8;
    g_ecx=g_eax-1;
    player_sub(g_ecx,13);
    if (g_ecx<14) FC_SWITCH(0x446950+4*g_ecx);
    pilot_command(fc_linked_methods(g_eax).player);
}

void fc_guest_resume_player_mech_method_0(void) { pilot_command(FC_PILOT_SIZE); }
void fc_guest_resume_player_mech_method_1(void) { pilot_command(FC_PILOT_INIT); }
void fc_guest_resume_player_mech_method_2(void) { pilot_command(FC_PILOT_DIFFERENT); }
void fc_guest_resume_player_mech_method_3(void) { pilot_command(FC_PILOT_TICK); }
void fc_guest_resume_player_mech_method_4(void) { pilot_command(FC_PILOT_DEATH); }
void fc_guest_resume_player_mech_method_5(void) { pilot_command(FC_PILOT_RELEASE); }
void fc_guest_resume_player_mech_method_6(void) { pilot_command(FC_PILOT_HIT); }
void fc_guest_resume_player_mech_method_7(void) { pilot_command(FC_PILOT_EMPTY); }
void fc_guest_resume_player_mech_method_8(void) { pilot_command(FC_PILOT_CONTACT); }
void fc_guest_resume_player_mech_method_9(void) { pilot_command(FC_PILOT_COMMON); }

/* Class 18 is the player's visual proxy. Contact goes to the owner with a final 1. */
static void body_command(enum FcBodyAction action) {
    uint32_t f=g_esp;
    switch (action) {
    case FC_BODY_SIZE: g_eax=184; break;
    case FC_BODY_INIT:
        g_eax=MEM32(f+16);
        g_ecx=MEM32(f+12);
        g_edx=MEM32(f+8);
        ROUTERSVC_INVOKE(f,0x447a1c,FC_ENTRY(fc_guest_proxyinitialize),g_edx,g_ecx,g_eax);
        router_zero();
        break;
    case FC_BODY_DIFFERENT:
        g_edx=routersvc_word(MEM32(f+8)+PC_PROXY_OWNER);
        g_ecx=MEM32(f+12);
        player_sub(g_edx,g_ecx);
        g_eax=g_edx!=g_ecx;
        break;
    case FC_BODY_DRAW: {
        g_eax=MEM32(f+8);
        g_ecx=routersvc_word(g_eax+PC_PROXY_OWNER);
        uint32_t flags=routersvc_byte(g_ecx+PC_ACTOR_FLAGS);
        if (flags&32) router_zero();
        else {
            fc_frame_test8(flags,32);
            ROUTERSVC_INVOKE(f,0x447a4e,FC_ENTRY(fc_guest_proxydraw),g_eax);
            g_eax=5;
        }
        break;
    }
    case FC_BODY_CONTACT:
        MEM32(f-4)=1;
        MEM32(f-8)=MEM32(f+16);
        g_edx=MEM32(f+8);
        MEM32(f-12)=MEM32(f+12);
        g_eax=routersvc_word(g_edx+PC_PROXY_OWNER);
        MEM32(f-16)=g_eax;
        MEM32(f-20)=g_ecx;
        routersvc_call(0x447a74,FC_ENTRY(fc_guest_playerimpact),f-24,5);
        break;
    case FC_BODY_EMPTY: router_zero(); break;
    case FC_BODY_STOP: {
        g_edx=routersvc_word(0x511f80);
        uint32_t state=routersvc_word(g_edx+92);
        if (state==1) {
            router_zero();
            break;
        }
        player_sub(state,1);
    }
        /* fall through */
    case FC_BODY_COMMON:
        g_edx=MEM32(f+12);
        g_eax=MEM32(f+8);
        ROUTERSVC_INVOKE(f,0x447a9c,FC_ENTRY(fc_guest_common_actor_method),g_ecx,g_eax,g_edx,MEM32(f+16));
        break;
    }
    g_esp=f+4;
}

void fc_guest_player_proxy_method(void) {
    g_ecx=MEM32(g_esp+4);
    g_eax=g_ecx-1;
    player_sub(g_eax,13);
    if (g_eax<14) FC_SWITCH(0x447aa8+4*g_eax);
    body_command(fc_linked_methods(g_ecx).proxy);
}

void fc_guest_resume_player_proxy_method_0(void) { body_command(FC_BODY_SIZE); }
void fc_guest_resume_player_proxy_method_1(void) { body_command(FC_BODY_INIT); }
void fc_guest_resume_player_proxy_method_2(void) { body_command(FC_BODY_DIFFERENT); }
void fc_guest_resume_player_proxy_method_3(void) { body_command(FC_BODY_DRAW); }
void fc_guest_resume_player_proxy_method_4(void) { body_command(FC_BODY_CONTACT); }
void fc_guest_resume_player_proxy_method_5(void) { body_command(FC_BODY_STOP); }
void fc_guest_resume_player_proxy_method_6(void) { body_command(FC_BODY_EMPTY); }
void fc_guest_resume_player_proxy_method_7(void) { body_command(FC_BODY_COMMON); }

static void projectile_return(uint32_t f) {
    router_command_end(f);
    g_esp=f+16;
}

/* Both child types sample a point on the live model after advancing. */
static void projectile_model_point(uint32_t f,bool mine) {
    g_edx=routersvc_i16(g_esi+PC_ACTOR_FRAME);
    g_eax=routersvc_word(g_esi+PC_ACTOR_MODEL);
    MEM32(f-4)=g_esi+PC_ACTOR_BOUND_CENTER;
    if (mine) g_esi+=PC_ACTOR_BASIS;
    g_ecx=routersvc_word(g_eax+PC_MODEL_CONTACT_BOXES);
    player_shift(g_edx<<4,(g_edx>>28)&1);
    g_edx=pc_contact_boxes(g_ecx,g_edx);
    MEM32(f-8)=g_edx;
    MEM32(f-12)=mine?g_esi:g_edi;
    routersvc_call(mine?0x4240ec:0x423b57,FC_ENTRY(fc_guest_model_point),f-16,3);
}

/* Class 7. After advancing, choose a basis from the X and Y direction
   components. The ground distance check below uses X and Z instead. */
static void split_basis(uint32_t f) {
    g_eax=MEM32(f+28);
    g_ecx=MEM32(f+24);
    g_esi=MEM32(f+20);
    ROUTERSVC_INVOKE(f,0x423adf,FC_ENTRY(fc_guest_childspawn),g_esi,g_ecx,g_eax);

    uint32_t x=routersvc_word(g_esi+PC_MOTION_DIRECTION);
    uint32_t y=routersvc_word(g_esi+PC_MOTION_DIRECTION+4);
    g_edx=g_esi+PC_MOTION_DIRECTION;
    g_eax=(int32_t)y<0?UINT32_MAX:0;
    g_ecx=(int32_t)x<0?UINT32_MAX:0;
    g_ebx=fc_magnitude32(x)+fc_magnitude32(y);
    g_edi=g_esi+PC_ACTOR_BASIS;
    player_sub(g_ebx,16);
    MEM32(f-4)=g_edi;
    MEM32(f-8)=g_edx;
    if ((int32_t)g_ebx<16) routersvc_call(0x423b0e,FC_ENTRY(fc_guest_side_axis),f-12,0);
    else routersvc_call(0x423b15,FC_ENTRY(fc_guest_forward),f-12,0);
}

static void split_place(uint32_t f) {
    /* Both axis helpers leave two words on the stack at 423b1a. */
    player_add(f-8,8);
    g_edx=g_esi+PC_SPLIT_SOURCE_CENTER;
    g_eax=g_esi+PC_ACTOR_X;
    ROUTERSVC_INVOKE(f,0x423b28,FC_ENTRY(fc_guest_ground_separation),g_eax,g_edx);
    if ((int32_t)g_eax>0x58000) {
        player_sub(g_eax,0x58000);
        ROUTERSVC_INVOKE(f,0x423b38,FC_ENTRY(fc_guest_retireactor),g_esi);
    }
    projectile_model_point(f,false);
    router_zero();
}

static void split_forward_packet(uint32_t f) {
    g_eax=MEM32(f+24);
    g_edi=routersvc_word(g_eax+PC_PACKET_SOURCE);
    if (!g_edi) return;
    g_ecx=fc_frame_low8(g_ecx,routersvc_byte(g_eax+PC_SHOT_PACKET_FLAGS));
    g_esi=MEM32(f+20);
    fc_frame_test8(g_ecx,FC_SHOT_PACKET_CHECK_TEAM);
    if (g_ecx&FC_SHOT_PACKET_CHECK_TEAM) {
        g_edx=fc_frame_low8(g_edx,routersvc_byte(g_edi+PC_ACTOR_TEAM));
        g_ecx=fc_frame_low8(g_ecx,routersvc_byte(g_esi+PC_ACTOR_TEAM));
        if ((uint8_t)g_edx==(uint8_t)g_ecx) return;
        fc_frame_cmp8(g_edx,g_ecx);
    }
    g_ecx=MEM32(f+28);
    ROUTERSVC_INVOKE(f,0x423be7,FC_ENTRY(fc_guest_common_actor_method),g_ebx,g_esi,g_eax,g_ecx);
}

static void split_command(enum FcProjectileAction action) {
    uint32_t f=g_esp;
    switch (action) {
    case FC_PROJECTILE_SIZE: g_eax=PC_SPLIT_BYTES; break;
    case FC_PROJECTILE_INIT:
        g_eax=MEM32(f+28);
        g_ecx=MEM32(f+24);
        g_edx=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x423ac2,FC_ENTRY(fc_guest_splitsetup),g_edx,g_ecx,g_eax);
        router_zero();
        break;
    case FC_PROJECTILE_TICK:
        split_basis(f);
        split_place(f);
        break;
    case FC_PROJECTILE_QUERY:
        /* Compare the shell's entire number first. Only a different
           number needs the exact source pointer check. */
        g_eax=MEM32(f+20);
        g_ecx=MEM32(f+24);
        g_edx=fc_frame_low16(g_edx,routersvc_half(g_eax+PC_ACTOR_NUMBER));
        if ((uint16_t)g_edx!=routersvc_half(g_ecx+PC_ACTOR_NUMBER)) {
            uint32_t source=routersvc_word(g_eax+PC_SPLIT_SOURCE);
            if (source!=g_ecx) {
                player_sub(source,g_ecx);
                g_eax=1;
                break;
            }
        }
        router_zero();
        break;
    case FC_PROJECTILE_CONTACT:
        g_eax=MEM32(f+20);
        routersvc_store16(g_eax+PC_ACTOR_HEALTH,UINT16_MAX);
        router_zero();
        break;
    case FC_PROJECTILE_DEATH:
        g_esi=MEM32(f+28);
        g_edi=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x423ba2,FC_ENTRY(fc_guest_radiusmethod),g_edi,g_esi);
        g_ecx=MEM32(f+24);
        ROUTERSVC_INVOKE(f,0x423bb2,FC_ENTRY(fc_guest_common_actor_method),g_ebx,g_edi,g_ecx,g_esi);
        break;
    case FC_PROJECTILE_PACKET:
        split_forward_packet(f);
        router_zero();
        break;
    case FC_PROJECTILE_IGNORE: router_zero(); break;
    case FC_PROJECTILE_COMMON:
        g_edx=MEM32(f+28);
        g_eax=MEM32(f+24);
        g_ecx=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x423c05,FC_ENTRY(fc_guest_common_actor_method),g_ebx,g_ecx,g_eax,g_edx);
        break;
    }
    projectile_return(f);
}

void fc_guest_split_effect_method(void) {
    fc_frame_save_ebx_esi_edi(g_esp);
    g_ebx=MEM32(g_esp+4);
    g_esp-=12;
    g_eax=g_ebx-1;
    player_sub(g_eax,10);
    if (g_eax<11) FC_SWITCH(0x423c14+4*g_eax);
    split_command(fc_split_mine_action(g_ebx));
}

void fc_guest_resume_split_effect_method_0(void) { split_command(FC_PROJECTILE_SIZE); }
void fc_guest_resume_split_effect_method_1(void) { split_command(FC_PROJECTILE_INIT); }
void fc_guest_resume_split_effect_method_2(void) { split_command(FC_PROJECTILE_TICK); }
void fc_guest_resume_split_effect_method_3(void) {
    uint32_t f=g_esp+8;
    split_place(f);
    projectile_return(f);
}
void fc_guest_resume_split_effect_method_4(void) { split_command(FC_PROJECTILE_QUERY); }
void fc_guest_resume_split_effect_method_5(void) { split_command(FC_PROJECTILE_CONTACT); }
void fc_guest_resume_split_effect_method_6(void) { split_command(FC_PROJECTILE_DEATH); }
void fc_guest_resume_split_effect_method_7(void) { split_command(FC_PROJECTILE_PACKET); }
void fc_guest_resume_split_effect_method_8(void) { split_command(FC_PROJECTILE_IGNORE); }
void fc_guest_resume_split_effect_method_9(void) { split_command(FC_PROJECTILE_COMMON); }

/* Class 15. The mine's owner link is optional. Its blast and its
   proximity scan use separate radii. */
static void mine_forward_packet(uint32_t f) {
    g_eax=MEM32(f+24);
    g_esi=routersvc_word(g_eax+PC_PACKET_SOURCE);
    if (!g_esi) return;
    uint32_t mask=routersvc_byte(g_eax+PC_SHOT_PACKET_FLAGS);
    g_ecx=MEM32(f+20);
    fc_frame_test8(mask,FC_SHOT_PACKET_CHECK_TEAM);
    if (mask&FC_SHOT_PACKET_CHECK_TEAM) {
        g_edx=fc_frame_low8(g_edx,routersvc_byte(g_esi+PC_ACTOR_TEAM));
        g_ebx=fc_frame_low8(g_ebx,routersvc_byte(g_ecx+PC_ACTOR_TEAM));
        if ((uint8_t)g_edx==(uint8_t)g_ebx) return;
        fc_frame_cmp8(g_edx,g_ebx);
    }
    g_edx=MEM32(f+28);
    ROUTERSVC_INVOKE(f,0x424166,FC_ENTRY(fc_guest_common_actor_method),g_edi,g_ecx,g_eax,g_edx);
}

static void mine_detonate(uint32_t f) {
    g_esi=MEM32(f+20);
    g_eax=routersvc_word(g_esi+PC_MINE_OWNER);
    g_ecx=routersvc_word(g_esi+PC_MINE_BLAST_RADIUS);
    g_edx=routersvc_i16(g_esi+PC_ACTOR_CONTACT_DAMAGE);
    MEM32(f-4)=g_eax;
    MEM32(f-8)=g_ecx;
    g_eax=g_esi+PC_ACTOR_X;
    MEM32(f-12)=g_edx;
    MEM32(f-16)=g_eax;
    routersvc_call(0x42418f,FC_ENTRY(fc_guest_effectarea),f-20,4);
    g_edx=MEM32(f+28);
    g_eax=MEM32(f+24);
    /* Area damage can run other actors. Use the current radius. */
    uint32_t radius=routersvc_word(g_esi+PC_MINE_BLAST_RADIUS);
    g_ecx=(uint32_t)((int32_t)radius>>1);
    player_shift(g_ecx,radius&1);
    MEM32(f-4)=g_edx;
    MEM32(f-8)=g_eax;
    MEM32(f-12)=g_esi;
    MEM32(f-16)=g_edi;
    routersvc_store(g_esi+PC_ACTOR_VOLUME_RADIUS,g_ecx);
    routersvc_call(0x4241ae,FC_ENTRY(fc_guest_common_actor_method),f-20,4);
}

static void mine_command(enum FcProjectileAction action) {
    uint32_t f=g_esp;
    switch (action) {
    case FC_PROJECTILE_SIZE: g_eax=PC_MINE_BYTES; break;
    case FC_PROJECTILE_INIT:
        g_eax=MEM32(f+28);
        g_ecx=MEM32(f+24);
        g_edx=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x4240b2,FC_ENTRY(fc_guest_minesetup),g_edx,g_ecx,g_eax);
        router_zero();
        break;
    case FC_PROJECTILE_TICK:
        g_eax=MEM32(f+24);
        g_esi=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x4240ca,FC_ENTRY(fc_guest_mineupdate),g_esi,g_eax);
        projectile_model_point(f,true);
        router_zero();
        break;
    case FC_PROJECTILE_QUERY: {
        /* Compare the owner's entire number, when present. A second
           mine is always excluded, including for an ownerless mine. */
        g_ecx=MEM32(f+24);
        g_eax=routersvc_word(MEM32(f+20)+PC_MINE_OWNER);
        if (g_eax) {
            g_edx=fc_frame_low16(g_edx,routersvc_half(g_eax+PC_ACTOR_NUMBER));
            if ((uint16_t)g_edx==routersvc_half(g_ecx+PC_ACTOR_NUMBER)) {
                router_zero();
                break;
            }
        }
        uint32_t type=routersvc_byte(g_ecx+PC_ACTOR_CLASS);
        if (type==FC_CLASS_MINE) router_zero();
        else {
            fc_frame_cmp8(type,FC_CLASS_MINE);
            g_eax=1;
        }
        break;
    }
    case FC_PROJECTILE_CONTACT:
        g_eax=MEM32(f+20);
        routersvc_store16(g_eax+PC_ACTOR_HEALTH,UINT16_MAX);
        router_zero();
        break;
    case FC_PROJECTILE_PACKET:
        mine_forward_packet(f);
        router_zero();
        break;
    case FC_PROJECTILE_DEATH:
        mine_detonate(f);
        router_zero();
        break;
    case FC_PROJECTILE_IGNORE: router_zero(); break;
    case FC_PROJECTILE_COMMON:
        g_ecx=MEM32(f+28);
        g_edx=MEM32(f+24);
        g_eax=MEM32(f+20);
        ROUTERSVC_INVOKE(f,0x4241cc,FC_ENTRY(fc_guest_common_actor_method),g_edi,g_eax,g_edx,g_ecx);
        break;
    }
    projectile_return(f);
}

void fc_guest_mine_method(void) {
    fc_frame_save_ebx_esi_edi(g_esp);
    g_esp-=12;
    g_edi=MEM32(g_esp+16);
    g_eax=g_edi-1;
    player_sub(g_eax,10);
    if (g_eax<11) FC_SWITCH(0x4241d8+4*g_eax);
    mine_command(fc_split_mine_action(g_edi));
}

void fc_guest_resume_mine_method_0(void) { mine_command(FC_PROJECTILE_SIZE); }
void fc_guest_resume_mine_method_1(void) { mine_command(FC_PROJECTILE_INIT); }
void fc_guest_resume_mine_method_2(void) { mine_command(FC_PROJECTILE_TICK); }
void fc_guest_resume_mine_method_3(void) { mine_command(FC_PROJECTILE_QUERY); }
void fc_guest_resume_mine_method_4(void) { mine_command(FC_PROJECTILE_CONTACT); }
void fc_guest_resume_mine_method_5(void) { mine_command(FC_PROJECTILE_PACKET); }
void fc_guest_resume_mine_method_6(void) { mine_command(FC_PROJECTILE_DEATH); }
void fc_guest_resume_mine_method_7(void) { mine_command(FC_PROJECTILE_IGNORE); }
void fc_guest_resume_mine_method_8(void) { mine_command(FC_PROJECTILE_COMMON); }
