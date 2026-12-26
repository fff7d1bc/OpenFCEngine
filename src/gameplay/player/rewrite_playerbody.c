/* Player actor, status records, proxy drawing and recovery.
   Guest calls still run through the same script and sampling boundaries. */
#include "native_playerbody.h"
#include "camera_options.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/combat/native_health.h"
#include "native_recovery.h"
#include "rewrite_form_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "input/native_action.h"
#include "gameplay/combat/native_lock.h"
#include "rewrite_playerbody_frame.h"

enum { METER_TEMPLATE=0x48c550 };

static inline void body_cmp8(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),a<<24,b<<24,(a&255)<(b&255));
}

void fc_guest_metersreset(void) {
    playerbody_store16(PC_PLAYER_OVERRIDE,0);
    g_esp+=4;
}

static void meter_copy(uint32_t dest) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    for (unsigned i=0;i<PC_METER_BYTES;i+=4)
        playerbody_store(dest+i,playerbody_word(METER_TEMPLATE+i));
    g_ecx=0;
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_meterattach(void) {
    g_eax=MEM32(g_esp+4);
    meter_copy(pc_player_meter(g_eax,0));
}
void fc_guest_meterreset(void) { meter_copy(MEM32(g_esp+4)); }

void fc_guest_meterset(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    uint32_t maximum=MEM32(sp+12);
    FcMeter m=fc_meter_create(MEM32(sp+8),maximum);
    g_ecx=MEM32(sp+4);
    playerbody_store(g_ecx,maximum);
    playerbody_store(g_ecx+PC_METER_CURRENT,m.current);
    playerbody_store(g_ecx+PC_METER_SCALE,m.scale);
    playerbody_store(g_ecx+PC_METER_THRESHOLD,m.threshold);
    playerbody_store8(g_ecx+PC_METER_BAND,m.state);
    g_eax=maximum>>31;
    g_edx=m.threshold;
    if (m.state==FC_METER_HIGH) player_sub(m.current,m.threshold);
    else player_test(m.current);
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_meterupdate(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_ecx=fc_meter_amount(MEM32(sp+12));
    g_eax=pc_player_meter(g_esi,MEM32(sp+8));
    g_edx=playerbody_word(g_eax+PC_METER_THRESHOLD);
    playerbody_store(g_eax+PC_METER_CURRENT,g_ecx);
    player_sub(g_ecx,g_edx);
    if (fc_meter_promotes((int32_t)g_ecx,(int32_t)g_edx)) {
        playerbody_store8(g_eax+PC_METER_BAND,FC_METER_HIGH);
    } else {
        uint8_t prior=(uint8_t)playerbody_byte(g_eax+PC_METER_BAND);
        g_edx=fc_frame_low8(g_edx,prior);
        enum FcMeterDrop transition=fc_meter_drop(prior,g_ecx);
        body_cmp8(prior,FC_METER_HIGH);
        if (transition==FC_METER_WARN) {
            playerbody_store8(g_eax+PC_METER_BAND,FC_METER_LOW);
            PLAYERBODY_INVOKE(sp-4,0x4482cb,FC_ENTRY(fc_guest_playersound),g_esi,g_eax,FC_METER_LOW);
        } else {
            body_cmp8(prior,FC_METER_LOW);
            if (prior==FC_METER_LOW) player_test(g_ecx);
            if (transition==FC_METER_DRAINED) {
                playerbody_store8(g_eax+PC_METER_BAND,FC_METER_EMPTY);
                PLAYERBODY_INVOKE(sp-4,0x4482e6,FC_ENTRY(fc_guest_playersound),g_esi,g_eax,FC_METER_EMPTY);
            }
        }
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Assemble the class-18 attachment description in the caller's frame.
   The owner pointer, model and two independent slot bytes all survive
   the factory callback. Leave the unused packet bytes alone. */
void fc_guest_playerattach(void) {
    uint32_t sp=g_esp,f=sp-64;
    MEM32(f+4)=g_ebx;
    MEM32(f)=g_esi;
    g_esi=MEM32(sp+4);
    g_ebx=0;
    MEM32(f+24)=playerbody_half(g_esi+PC_ACTOR_NUMBER);
    MEM8(f+53)=playerbody_byte(g_esi+0x17);
    MEM32(f+44)=playerbody_word(g_esi+PC_ACTOR_FLAGS);
    MEM16(f+48)=playerbody_half(g_esi+PC_ACTOR_HEALTH);
    MEM32(f+16)=f+24;
    MEM8(f+52)=playerbody_byte(g_esi+0x18);
    g_eax=fc_frame_low16(f+24,playerbody_half(g_esi+PC_ACTOR_CONTACT_DAMAGE));
    g_ecx=f+32;
    g_edx=g_esi+0x28;
    MEM32(f+8)=pc_constructed_callback(FC_CLASS_PLAYER_PROXY);
    MEM32(f+12)=0;
    MEM32(f+20)=0;
    MEM8(f+28)=FC_CLASS_PLAYER_PROXY;
    MEM16(f+50)=g_eax;
    player_test(0);
    PLAYERBODY_INVOKE(f,0x446d13,FC_ENTRY(fc_guest_frame_socket),g_edx,0,g_ecx);
    g_eax=fc_frame_low8(g_eax,playerbody_byte(g_esi+0x92));
    g_ecx=fc_frame_low8(g_ecx,playerbody_byte(g_esi+0x93));
    g_edx=f+8;
    MEM32(f+60)=g_esi;
    MEM8(f+56)=0;
    MEM8(f+57)=0;
    MEM8(f+55)=0;
    MEM8(f+58)=g_eax;
    MEM8(f+59)=g_ecx;
    PLAYERBODY_INVOKE(f,0x446d44,FC_ENTRY(fc_guest_createactor),g_edx);
    g_esi=MEM32(f);
    g_ebx=MEM32(f+4);
    player_add(sp-56,56);
    g_esp=sp+4;
}

void fc_guest_proxyinitialize(void) {
    uint32_t sp=g_esp,f=sp-12;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_esi=MEM32(sp+4);
    g_edi=MEM32(sp+8);
    g_eax=MEM32(sp+12);
    PLAYERBODY_INVOKE(f,0x447af4,FC_ENTRY(fc_guest_common_actor_method),2,g_esi,g_edi,g_eax);

    g_ebx=playerbody_word(g_edi+8);
    g_edi=g_esi+PC_ACTOR_MODEL;
    g_eax=playerbody_word(g_ebx+0x24);
    playerbody_store(g_esi+PC_PROXY_OWNER,g_eax);
    g_ecx=playerbody_word(g_eax+0xe0);
    PLAYERBODY_INVOKE(f,0x447b15,FC_ENTRY(fc_guest_framepose),g_edi,g_ecx,0);

    uint32_t flags=playerbody_byte(g_esi+0x72)|0x30;
    g_edx=g_esi+PC_PROXY_ANIMATION;
    playerbody_store8(g_esi+0x72,flags);
    g_eax=playerbody_word(g_edi);
    g_ecx=playerbody_word(g_eax+16);
    fc_frame_test8(flags,flags);
    PLAYERBODY_INVOKE(f,0x447b36,FC_ENTRY(fc_guest_clip_initialize),g_ecx,g_edx,1,0);

    g_ebx+=8;
    playerbody_store(g_esi+0x74,0);
    g_edx=g_esi+0x50;
    playerbody_store(g_edx,playerbody_word(g_ebx));
    playerbody_store(g_edx+4,playerbody_word(g_ebx+4));
    uint32_t mode=playerbody_word(g_esi+PC_ACTOR_FLAGS);
    playerbody_store(g_edx+8,playerbody_word(g_ebx+8));
    uint32_t socket=playerbody_i16(g_esi+0x70);
    playerbody_store(g_esi+PC_ACTOR_FLAGS,(mode&0xbfffffffu)|0xa20210u);
    g_ecx=playerbody_word(g_edi);
    uint32_t out=g_esi+0x5c;
    g_esi+=0x2c;
    g_edx=playerbody_word(g_ecx+0x34);
    g_eax=g_edx+8+(socket<<4);
    player_shift(socket<<4,(socket>>28)&1);
    PLAYERBODY_INVOKE(f,0x447b86,FC_ENTRY(fc_guest_model_point),g_esi,g_eax,out);
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Each latch tracks its own button state. The first sampled input
   controls the two direct requests even if a latch changes the actor. */
void fc_guest_playerfire(void) {
    uint32_t sp=g_esp,f=sp-12;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_ebx=MEM32(sp+4);
    g_esi=playerbody_word(g_ebx+PC_ACTOR_PLAYER);
    g_eax=fc_frame_low8(g_eax,playerbody_byte(g_esi+PC_PLAYER_SUPPRESS_INPUT));
    fc_frame_test8(g_eax,g_eax);
    if (!(uint8_t)g_eax) {
        g_edi=playerbody_word(g_esi+PC_PLAYER_ACTIONS);
        g_eax=g_esi+0x3c;
        PLAYERBODY_INVOKE(f,0x4452c3,FC_ENTRY(fc_guest_action_sample),g_edi,g_eax);
        g_edx=playerbody_word(g_esi+PC_PLAYER_ACTIONS);
        g_ecx=g_esi+0x34;
        PLAYERBODY_INVOKE(f,0x4452d3,FC_ENTRY(fc_guest_action_sample),g_edx,g_ecx);
        g_ecx=playerbody_word(g_esi+PC_PLAYER_ACTIONS);
        g_eax=g_esi+0x4c;
        PLAYERBODY_INVOKE(f,0x4452e3,FC_ENTRY(fc_guest_action_sample),g_ecx,g_eax);
        g_eax=playerbody_word(g_esi+0x38);
        if (!g_eax) {
            player_test(0);
            PLAYERBODY_INVOKE(f,0x4452f5,FC_ENTRY(fc_guest_lock_acquire),g_ebx,FC_LOCK_CYCLE);
        }
        if (g_edi&FC_PLAYER_GUN) {
            player_flags(FK_TEST,g_edi,FC_PLAYER_GUN,0);
            PLAYERBODY_INVOKE(f,0x445308,FC_ENTRY(fc_guest_triggercheck),g_ebx,FC_WEAPON_GUN);
        }
        if (g_edi&FC_PLAYER_HEAVY) {
            player_flags(FK_TEST,g_edi,FC_PLAYER_HEAVY,0);
            PLAYERBODY_INVOKE(f,0x44531b,FC_ENTRY(fc_guest_triggercheck),g_ebx,FC_WEAPON_HEAVY);
        }
        g_eax=playerbody_word(g_esi+0x50);
        g_edx=playerbody_byte(g_esi+PC_WEAPON_LATCH);
        player_sub(g_eax,g_edx);
        if (g_eax==g_edx) PLAYERBODY_INVOKE(f,0x445335,FC_ENTRY(fc_guest_triggercheck),g_ebx,FC_WEAPON_SPECIAL);
    }
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* The common packet hook saw the packet word and temporary health.
   This notification uses the resolved source number and player health
   after protection. The script can still change who shares the hit. */
static void body_notify_hit(uint32_t f) {
    player_flags(FK_TEST,g_ecx,FC_SOURCE_MASK,0);
    g_ecx&=FC_SOURCE_MASK;
    PLAYERBODY_INVOKE(f,0x446692,FC_ENTRY(fc_guest_find_actor_by_id),g_ecx);
    uint32_t source=g_eax?(playerbody_half(g_eax+PC_ACTOR_NUMBER)&0x3fff):UINT32_MAX;
    MEM32(f-4)=g_ebx;
    g_ecx=playerbody_word(g_ebx+PC_ACTOR_HIT_SCRIPT);
    MEM32(f-8)=source;
    uint32_t health=playerbody_half(g_ebx+PC_ACTOR_HEALTH);
    player_flags(FK_NARROW(FK_CMP,16),health<<16,0,0);
    g_eax=(int16_t)health<0;
    MEM32(f-12)=g_eax;
    MEM32(f-16)=g_ecx;
    playerbody_call(0x4466bf,FC_ENTRY(fc_guest_mission_expression),f-20,4);
}

static void body_shared_hit(uint32_t f) {
    uint32_t players=playerbody_word(PC_PLAYER_COUNT);
    player_sub(players,1);
    if ((int32_t)players<=1) return;
    g_edx=playerbody_word(PC_SESSION);
    g_eax=playerbody_word(g_edx+PC_SESSION_MODE);
    player_test(g_eax);
    if (g_eax) return;
    /* In Crime War, send the full amount directly to fc_guest_reducehealth
       for the other occupied slot. Each player has separate protection.
       A callback can replace a player or its private state. */
    g_esi=PC_PLAYER_ACTORS;
    for (g_edi=0;g_edi<2;++g_edi,g_esi+=4) {
        g_eax=playerbody_word(g_ebx+PC_ACTOR_PLAYER);
        g_ecx=playerbody_i8(g_eax+PC_PLAYER_INDEX);
        if (g_ecx==g_edi) continue;
        g_eax=playerbody_word(g_esi);
        if (g_eax) {
            player_test(g_eax);
            PLAYERBODY_INVOKE(f,0x4466fd,FC_ENTRY(fc_guest_reducehealth),g_eax,g_ebp);
        }
    }
    player_sub(g_esi,PC_PLAYER_ACTORS+2*4);
}

void fc_guest_playerhit(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_ebx=MEM32(sp+4);
    g_eax=fc_frame_low8(g_eax,playerbody_byte(g_ebx+PC_ACTOR_FLAGS));
    fc_frame_test8(g_eax,FC_ACTOR_REJECT_HITS);
    if (!(g_eax&FC_ACTOR_REJECT_HITS)) {
        g_ebp=MEM32(sp+8);
        PLAYERBODY_INVOKE(f,0x446649,FC_ENTRY(fc_guest_reducehealth),g_ebx,g_ebp);
        g_ecx=MEM32(sp+12);
        if ((int16_t)playerbody_half(g_ebx+PC_ACTOR_HEALTH)<0) playerbody_store(g_ebx+PC_ACTOR_KILLER,g_ecx);
        if ((int32_t)g_ebp>0) {
            g_edi=playerbody_word(g_ebx+PC_ACTOR_FLAGS);
            g_eax=playerbody_word(g_ebx+PC_ACTOR_PROXY);
            g_edx=FC_ACTOR_HIT;
            g_edi|=g_edx;
            playerbody_store(g_ebx+PC_ACTOR_FLAGS,g_edi);
            g_esi=playerbody_word(g_eax+PC_ACTOR_FLAGS)|g_edx;
            playerbody_store(g_eax+PC_ACTOR_FLAGS,g_esi);
        }
        g_eax=playerbody_word(g_ebx+PC_ACTOR_HIT_SCRIPT);
        if (g_eax) body_notify_hit(f);
        body_shared_hit(f);
    }
    fc_frame_return(sp);
}

void fc_guest_playerimpact(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    uint32_t kind=MEM32(sp+4);
    g_eax=MEM32(sp+12);
    if (kind==FC_HIT_IMPACT) {
        g_ecx=playerbody_word(g_eax+PC_PACKET_SOURCE);
        g_ebp=g_ecx?(playerbody_word(g_ecx+PC_ACTOR_ID)|FC_IMPACT_ID_TAG):0;
        g_edi=playerbody_i16(g_eax+PC_IMPACT_AMOUNT);
        g_esi=MEM32(sp+8);
        g_ebx=playerbody_byte(g_eax+PC_IMPACT_KIND);
        FcHitEffect effect=fc_hit_effect((uint8_t)g_ebx);
        if (effect.start_effect) {
            g_eax=playerbody_word(g_esi+PC_ACTOR_PLAYER);
            playerbody_store16(g_eax+PC_PLAYER_EFFECT_TIME,FC_IMPACT_EFFECT_TIME);
            player_sub(g_ebx,16);
            PLAYERBODY_INVOKE(f,0x446db2,FC_ENTRY(fc_guest_effectrequest),g_esi,0xcd,0,1,0);
        }
        if (effect.update_kind) {
            uint32_t mode=playerbody_byte(g_esi+PC_ACTOR_DAMAGE_KIND);
            g_ebx=effect.mark;
            g_eax=fc_frame_low8(g_eax,mode|g_ebx);
            playerbody_store8(g_esi+PC_ACTOR_DAMAGE_KIND,g_eax);
        }
    } else {
        if (playerbody_byte(g_eax+PC_ACTOR_FLAGS)&0x40) goto done;
        g_esi=MEM32(sp+8);
        g_ebp=playerbody_word(g_eax+PC_ACTOR_ID);
        g_edi=playerbody_i16(g_eax+PC_ACTOR_CONTACT_DAMAGE);
        g_eax=fc_frame_low8(g_eax,playerbody_byte(g_esi+PC_ACTOR_DAMAGE_KIND)&15);
        playerbody_store8(g_esi+PC_ACTOR_DAMAGE_KIND,g_eax);
    }
    if (fc_hit_positive(FC_HIT_CONTACT,(uint16_t)g_edi)) {
        player_test(g_edi);
        PLAYERBODY_INVOKE(f,0x446dec,FC_ENTRY(fc_guest_playerhit),g_esi,g_edi,g_ebp);
    }
done:
    g_eax=0;
    player_test(0);
    fc_frame_return(sp);
}

enum { BODY_CAMERA_TABLE=0x48c2a8, BODY_CAMERA_CHOICE=0x48c468 };

static void body_camera_heights(uint32_t f) {
    g_eax=playerbody_word(BODY_CAMERA_TABLE+4);
    if ((int32_t)g_eax>=0) return;
    player_sub(g_eax,0);
    g_esi=BODY_CAMERA_TABLE+4;
    for (g_edi=9;g_edi;) {
        g_eax=playerbody_i16(g_esi-2);
        PLAYERBODY_INVOKE(f,0x446261,FC_ENTRY(fc_guest_camera_pitch),g_eax);
        playerbody_store(g_esi,g_eax);
        g_esi+=20;
        player_flags(FK_DEC,g_edi,1,0);
        --g_edi;
    }
}

static unsigned body_spawn_state(uint32_t f,uint32_t source,uint32_t actor) {
    uint32_t heading=playerbody_half(source+0x24);
    g_edi=actor;
    g_esi=playerbody_word(actor+PC_ACTOR_PLAYER);
    FcRespawnPose pose=fc_respawn_pose((int16_t)heading);
    playerbody_store16(actor+PC_ACTOR_HEADING,heading);
    if (pose.alternate) playerbody_store16(actor+PC_ACTOR_HEADING,pose.heading);
    playerbody_store8(g_esi+PC_PLAYER_REQUESTED_FORM,pose.alternate);
    playerbody_store8(g_esi+PC_PLAYER_FORM,pose.alternate);
    playerbody_store16(actor+0xb2,0);
    playerbody_store16(actor+0xb4,0);

    /* A negative signed index also fails the unsigned slot check. Spawn
       takes only the low byte of each live session word. */
    uint32_t slot=playerbody_i8(g_esi+PC_PLAYER_INDEX);
    if (slot<2) {
        for (unsigned i=0;i<FC_WEAPON_SLOTS;i++) {
            uint32_t session=playerbody_word(PC_SESSION);
            uint32_t id=playerbody_byte(session+pc_session_weapon_offset(slot,i));
            playerbody_store8(pc_weapon_id(g_esi,i),id);
        }
    }
    player_add(source,8);
    playerbody_store16(g_esi+0xa0,0);
    playerbody_store8(g_esi+PC_PLAYER_FORM_DIRECTION,0);
    playerbody_store(g_esi+PC_PLAYER_FORM_BLEND,0);
    playerbody_store(g_esi+0x44,FC_INPUT_CAMERA);
    playerbody_store(g_esi+0x48,2);
    fc_camera_options camera=fc_camera_defaults();
#ifdef FC_DESKTOP_PLAYER
    camera=fc_camera_for_player(slot);
#endif
    unsigned mode=fc_camera_start(camera);
    playerbody_store8(g_esi+0xa4,mode);
    playerbody_store16(g_esi+0xa8,0);
    playerbody_store16(g_esi+PC_PLAYER_EFFECT_TIME,0);
    playerbody_store(g_esi+PC_PLAYER_TARGET,0);
    playerbody_store16(g_esi+0xae,900);

    g_eax=g_edx=actor+PC_ACTOR_X;
    g_ebp=playerbody_word(source+8);
    MEM32(f-4)=MEM32(f-8)=0;
    playerbody_store(g_edx,g_ebp);
    g_ebp=playerbody_word(source+12);
    MEM32(f-12)=0;
    MEM32(f-16)=g_eax;
    playerbody_store(g_edx+4,g_ebp);
    g_ecx=playerbody_word(source+16);
    playerbody_store(g_edx+8,g_ecx);
    playerbody_call(0x446383,FC_ENTRY(fc_guest_floorquery),f-20,4);
    playerbody_store(g_edi+PC_ACTOR_Y,g_eax);

    /* Initial latch states are released, with a separate repeat value. */
    g_eax=2;
    playerbody_store(g_esi+0x34,FC_INPUT_CHANGE_TARGET);
    MEM32(f-4)=g_esi;
    playerbody_store(g_esi+0x38,2);
    playerbody_store(g_esi+0x4c,FC_PLAYER_SPECIAL);
    playerbody_store(g_esi+0x50,2);
    playerbody_store8(g_esi+0xa5,3);
    playerbody_store(g_esi+PC_PLAYER_ACTIONS,0);
    playerbody_store(g_esi+0x31c,FC_INPUT_MAP);
    playerbody_store(g_esi+PC_PLAYER_MAP_STATE,2);
    playerbody_store8(g_esi+PC_PLAYER_SUPPRESS_INPUT,0);
    playerbody_store(g_esi+0x3c,FC_PLAYER_USE);
    playerbody_store(g_esi+0x40,2);
    playerbody_call(0x4463d2,FC_ENTRY(fc_guest_meterattach),f-8,1);
    playerbody_store16(g_edi+0xbe,0);
    playerbody_store16(g_edi+0xc0,0);
    /* Regions can load after the player. Keep a restricted request for
       the first ordinary view update, but seed an unrestricted pose. */
    return mode<FC_CAMERA_CROWD ? mode : fc_camera_outside(camera);
}

static void body_spawn_camera(uint32_t f,unsigned mode) {
    playerbody_call(0x4463e8,FC_ENTRY(fc_guest_cameracreate),f-4,0);
    g_edx=(uint32_t)(int8_t)g_eax;
    MEM32(f-4)=g_edx;
    playerbody_store8(g_esi+0xac,g_eax);
    playerbody_call(0x4463f7,FC_ENTRY(fc_guest_viewselect),f-8,1);

    uint32_t blend=playerbody_word(g_esi+PC_PLAYER_FORM_BLEND);
    playerbody_store8(g_esi+0xa6,1);
    playerbody_store8(g_esi+0xa7,1);
    playerbody_store16(g_esi+0xaa,0);
    uint32_t choice=BODY_CAMERA_CHOICE+8*mode;
    uint32_t selector=playerbody_word(choice);
    int fixed=mode && (playerbody_word(choice+4)&2);
    g_ebp=BODY_CAMERA_TABLE+20*playerbody_i8(selector+1);
    MEM32(f-4)=blend;
    MEM32(f-8)=playerbody_i16(g_esi+0xa8);
    uint32_t heading=playerbody_i16(g_edi+PC_ACTOR_HEADING);
    if (fixed) heading=0u-1024;
    MEM32(f-12)=f+16;
    g_edx=playerbody_i16(g_ebp+2);
    /* The original call reuses its second argument for the camera offset. */
    MEM32(f+36)=g_ebp+8;
    MEM32(f-16)=g_ebp+8;
    MEM32(f-20)=playerbody_word(g_ebp+4);
    MEM32(f-24)=g_edx;
    uint32_t yaw=playerbody_i16(g_ebp);
    player_add(yaw,heading);
    g_ecx=yaw+heading;
    g_eax=g_edi+PC_ACTOR_X;
    MEM32(f-28)=g_ecx;
    MEM32(f-32)=heading;
    MEM32(f-36)=g_eax;
    playerbody_call(0x44645f,FC_ENTRY(fc_guest_viewpoint),f-40,9);

    g_edx=playerbody_i16(g_ebp+2);
    MEM32(f-4)=0;
    MEM32(f-8)=g_edx;
    yaw=playerbody_i16(g_ebp);
    g_ecx=playerbody_i16(g_edi+PC_ACTOR_HEADING);
    if (fixed) g_ecx=0u-1024;
    player_add(yaw,g_ecx);
    g_eax=yaw+g_ecx;
    MEM32(f-12)=g_eax;
    playerbody_call(0x44647b,FC_ENTRY(fc_guest_vieworient),f-16,3);
    g_edx=f+16;
    PLAYERBODY_INVOKE(f,0x446488,FC_ENTRY(fc_guest_viewplace),g_edx);

    uint32_t offset=MEM32(f+36);
    playerbody_store(g_esi+0xb0,playerbody_word(offset));
    g_edx=playerbody_word(offset+4);
    playerbody_store(g_esi+0xb4,g_edx);
    g_eax=playerbody_word(offset+8);
    playerbody_store(g_esi+0xb8,g_eax);
    g_ecx=playerbody_word(g_edi+PC_ACTOR_Y);
    g_eax|=255;
    playerbody_store(g_esi+0xd4,g_ecx);
    playerbody_store(g_esi+0xd8,0);
    playerbody_store8(g_esi+0x2fc,255);
    playerbody_store8(g_esi+0x312,255);
}

void fc_guest_playerinitialize(void) {
    uint32_t sp=g_esp,f=sp-28;
    fc_frame_save(sp-12);
    g_ebx=0;
    body_camera_heights(f);
    unsigned mode=body_spawn_state(f,MEM32(sp+4),MEM32(sp+8));
    body_spawn_camera(f,mode);
    fc_frame_return(sp-12);
    player_add(sp-12,12);
    g_esp=sp+4;
}
