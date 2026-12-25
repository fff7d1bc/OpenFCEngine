/* Player and proxy actor methods. Keep the guest frame across scene,
   script and model calls, including the bytes left over in local packets. */
#include "native_playerbody_actors.h"
#include "gameplay/actors/actor_callbacks.h"
#include "rendering/rewrite_draw_layout.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/combat/native_lock.h"
#include "native_recovery.h"
#include "native_form.h"
#include "rewrite_form_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "rewrite_playerbody_frame.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/local_lights.h"
#endif

enum { PBA_CAMERA=0x511f48 };

/* The shared finish can be reached with four registers still on the
   guest stack. Keep the supplied fill value and the incoming flags. */
void fc_guest_resume_playerfinalize_0(void) {
    for (unsigned i=0;i<12;i+=4) playerbody_store(g_esi+PC_PLAYER_VELOCITY_X+i,g_ebx);
    playerbody_store8(g_esi+PC_PLAYER_LOSS_MARKER,g_ebx);
    playerbody_store8(g_esi+PC_PLAYER_SURFACE_FACTOR,g_ebx);
    playerbody_store8(g_esi+PC_PLAYER_FORM_BLOCKED,g_ebx);
    playerbody_store16(g_esi+PC_PLAYER_BLINK,g_ebx);
    playerbody_store16(g_esi+PC_PLAYER_PROTECTION,g_ebx);
    playerbody_store16(g_esi+0xd0,g_ebx);
    playerbody_store16(g_esi+PC_PLAYER_IMPACT,g_ebx);
    fc_frame_return(g_esp+16);
}

void fc_guest_playerfinalize(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_edi=MEM32(sp+4);
    g_ebx=0;
    g_ebp=FC_FORM_UNIT;
    MEM32(f-4)=g_edi;
    g_esi=playerbody_word(g_edi+PC_ACTOR_PLAYER);
    playerbody_store8(g_edi+PC_MOTION_CLIP,0);
    for (unsigned i=0;i<12;i+=4) playerbody_store(g_esi+0x150+i,0);
    playerbody_store(g_esi+0x168,0);
    playerbody_store(g_esi+0x16c,g_ebp);
    playerbody_store(g_esi+0x170,0);
    playerbody_store8(g_edi+PC_MOTION_TURN_QUEUED,0);
    playerbody_store8(g_edi+PC_MOTION_FLAGS,1);
    playerbody_store8(g_edi+PC_MOTION_MODE,0);
    playerbody_store8(g_edi+PC_MOTION_DELAY,0);
    playerbody_store16(g_edi+PC_ACTOR_FORM_MARKER,0);
    playerbody_store16(g_esi+PC_PLAYER_RESPAWN,0);
    playerbody_store16(g_esi+PC_PLAYER_HOVER_IDLE,0);
    playerbody_store16(g_esi+PC_PLAYER_HOVER_TURN,0);
    playerbody_store8(g_edi+PC_MOTION_IDLE,0);
    player_test(0);
    playerbody_call(0x441b2b,FC_ENTRY(fc_guest_playerproxy),f-8,1);

    /* Each clip uses the form visible at its own selection point. */
    uint32_t form=playerbody_byte(g_esi+PC_PLAYER_FORM);
    int hover=form==FC_FORM_HOVER;
    FcFormAnimation idle=fc_form_idle(form);
    uint32_t track=g_edi+PC_MOTION_ANIMATION;
    if (hover) g_eax=track;
    else {
        g_eax=fc_frame_low8(g_eax,form);
        g_ecx=track;
    }
    MEM32(f-4)=g_ebx;
    MEM32(f-8)=1;
    playerbody_store16(g_edi+PC_ACTOR_FORM_HEIGHT,hover?4096:g_ebx);
    MEM32(f-12)=hover?idle.body:g_ebx;
    playerbody_store(g_esi+PC_PLAYER_FORM_BLEND,hover?g_ebp:g_ebx);
    MEM32(f-16)=track;
    fc_frame_cmp8(form,FC_FORM_HOVER);
    playerbody_call(0x441b72,FC_ENTRY(fc_guest_clip_select),f-20,4);

    g_edx=fc_form_idle(playerbody_byte(g_esi+PC_PLAYER_FORM)).proxy;
    g_eax=playerbody_word(g_edi+PC_ACTOR_PROXY);
    player_add(g_eax,PC_PROXY_ANIMATION);
    g_eax+=PC_PROXY_ANIMATION;
    PLAYERBODY_INVOKE(f,0x441b97,FC_ENTRY(fc_guest_clip_select),g_eax,g_edx,1,g_ebx);
    g_eax=playerbody_word(g_edi+PC_ACTOR_PROXY);
    g_ecx=playerbody_i16(g_eax+PC_PROXY_FRAME);
    player_add(g_eax,PC_ACTOR_MODEL);
    g_eax+=PC_ACTOR_MODEL;
    PLAYERBODY_INVOKE(f,0x441bb1,FC_ENTRY(fc_guest_frame_bounds),g_eax,g_ecx);
    g_edx=playerbody_i16(g_edi+PC_MOTION_FRAME);
    g_ebp=g_edi+PC_ACTOR_MODEL;
    PLAYERBODY_INVOKE(f,0x441bc5,FC_ENTRY(fc_guest_frame_bounds),g_ebp,g_edx);
    g_eax=playerbody_word(g_esi+PC_PLAYER_FORM_BLEND);
    g_ecx=g_esi+PC_PLAYER_SUPPORT_HISTORY;
    PLAYERBODY_INVOKE(f,0x441bdd,FC_ENTRY(fc_guest_player_footprint),g_ebp,g_ecx,g_eax,g_edi);
    playerbody_store(g_esi+PC_PLAYER_DISPLACEMENT_Z,g_ebx);
    playerbody_store(g_esi+PC_PLAYER_DISPLACEMENT_Y,g_ebx);
    playerbody_store(g_esi+PC_PLAYER_DISPLACEMENT_X,g_ebx);
    fc_guest_resume_playerfinalize_0();
}

void fc_guest_playerrespawn(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_esi=MEM32(sp+4);
    playerbody_store(g_esi+PC_ACTOR_ID,playerbody_word(g_esi+PC_ACTOR_ID)&~(uint32_t)FC_RECOVERY_HIDDEN);
    uint32_t proxy=playerbody_word(g_esi+PC_ACTOR_PROXY);
    playerbody_store(proxy+PC_ACTOR_ID,playerbody_word(proxy+PC_ACTOR_ID)&~(uint32_t)FC_RECOVERY_HIDDEN);
    g_edi=playerbody_word(g_esi+PC_ACTOR_PLAYER);
    g_ebx=fc_frame_low8(g_ebx,playerbody_byte(g_esi+PC_ACTOR_DAMAGE_KIND)&15);
    g_ebp=g_esi+PC_ACTOR_MODEL;
    playerbody_store8(g_esi+PC_ACTOR_DAMAGE_KIND,g_ebx);

    /* Place the body on its saved spawn, update the frame bounds, then
       place the proxy at the recomputed socket. */
    playerbody_store(g_esi+PC_ACTOR_X,playerbody_word(g_edi+PC_PLAYER_SPAWN_X));
    playerbody_store(g_esi+PC_ACTOR_Y,playerbody_word(g_edi+PC_PLAYER_SPAWN_Y));
    uint32_t z=playerbody_word(g_edi+PC_PLAYER_SPAWN_Z);
    uint32_t frame=playerbody_i16(g_esi+0x70);
    playerbody_store(g_esi+PC_ACTOR_Z,z);
    uint32_t mesh=playerbody_word(g_ebp);
    MEM32(f-4)=g_esi+PC_ACTOR_BOUND_CENTER;
    g_ecx=playerbody_word(mesh+0x34);
    g_eax=g_esi+PC_ACTOR_BASIS;
    g_edx=g_ecx+frame*16+8;
    MEM32(f-8)=g_edx;
    MEM32(f-12)=g_eax;
    player_shift(frame<<4,(frame>>28)&1);
    playerbody_call(0x447508,FC_ENTRY(fc_guest_model_point),f-16,3);
    g_ecx=playerbody_word(g_esi+PC_ACTOR_PROXY)+PC_ACTOR_X;
    g_ebx=0;
    player_test(0);
    PLAYERBODY_INVOKE(f,0x44751e,FC_ENTRY(fc_guest_frame_socket),g_ebp,0,g_ecx);

    /* A negative heading requests the alternate form. The original signed
       heading is visible before its magnitude is written back. */
    uint32_t heading=playerbody_i16(g_edi+PC_PLAYER_SPAWN_HEADING);
    FcRespawnPose pose=fc_respawn_pose((int16_t)heading);
    playerbody_store16(g_esi+PC_ACTOR_HEADING,heading);
    if (pose.alternate) playerbody_store16(g_esi+PC_ACTOR_HEADING,pose.heading);
    playerbody_store8(g_edi+PC_PLAYER_REQUESTED_FORM,pose.alternate);
    playerbody_store8(g_edi+PC_PLAYER_FORM,pose.alternate);
    g_ebp=playerbody_word(g_esi+PC_ACTOR_FLAGS)&0xfcffffef;
    proxy=playerbody_word(g_esi+PC_ACTOR_PROXY);
    playerbody_store16(g_esi+0xb4,0);
    playerbody_store16(g_esi+0xb2,0);
    playerbody_store(g_esi+PC_ACTOR_SUPPORT,0);
    playerbody_store(g_esi+PC_ACTOR_FLAGS,g_ebp);
    uint32_t flags=playerbody_word(proxy+PC_ACTOR_FLAGS);
    playerbody_store(proxy+PC_ACTOR_FLAGS,flags&0xfcffffff);
    playerbody_store8(g_edi+PC_PLAYER_FORM_DIRECTION,0);

    g_edx=playerbody_i16(g_esi+PC_ACTOR_MAX_HEALTH);
    g_eax=fc_frame_low16(proxy,g_edx);
    MEM32(f-4)=g_edx;
    MEM32(f-8)=g_ebx;
    MEM32(f-12)=g_edi;
    playerbody_store16(g_esi+PC_ACTOR_HEALTH,g_eax);
    player_flags(FK_TEST,flags,0xfcffffff,0);
    playerbody_call(0x4475a4,FC_ENTRY(fc_guest_meterupdate),f-16,3);
    PLAYERBODY_INVOKE(f,0x4475b1,FC_ENTRY(fc_guest_supplyrefill),g_esi,FC_WEAPON_GUN,UINT32_MAX,g_ebx);
    PLAYERBODY_INVOKE(f,0x4475bf,FC_ENTRY(fc_guest_supplyrefill),g_esi,FC_WEAPON_HEAVY,UINT32_MAX,g_ebx);
    PLAYERBODY_INVOKE(f,0x4475cd,FC_ENTRY(fc_guest_supplyrefill),g_esi,FC_WEAPON_SPECIAL,UINT32_MAX,g_ebx);

    /* Recovery clears the three boost counts after normal refills.
       It deliberately leaves the shared definition descriptors alone. */
    g_eax=pc_ammo(g_edi,0,FC_AMMO_BOOST);
    g_ecx=0;
    playerbody_reset_word(g_eax,0);
    MEM32(f-4)=g_esi;
    playerbody_store16(g_eax+4,0);
    player_test(0);
    playerbody_call(0x4475e4,FC_ENTRY(fc_guest_playerfinalize),f-8,1);
    g_eax=playerbody_word(g_esi+0x98);
    player_sub(g_eax,g_ebx);
    if (g_eax!=g_ebx)
        PLAYERBODY_INVOKE(f,0x4475fb,FC_ENTRY(fc_guest_mission_expression),g_eax,g_ebx,UINT32_MAX,g_esi);
    fc_frame_return(sp);
}

/* A class-7 fragment request uses a partial 76-byte payload. Its factory
   sees the original camera again, after the launch direction was computed
   under the player's camera. */
void fc_guest_deathpart(void) {
    uint32_t sp=g_esp,f=sp-104,request=f+12,data=f+28;
    MEM32(request+8)=data;
    uint32_t actor=MEM32(sp+12);
    MEM32(f+8)=g_ebx;
    uint32_t id=playerbody_half(actor+0x14)|0x8000;
    uint32_t kind=playerbody_byte(actor+0x16);
    g_ebx=fc_frame_low8(g_ebx,kind);
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    MEM32(request)=pc_constructed_callback(FC_CLASS_SPLIT);
    MEM32(request+4)=0;
    MEM32(request+12)=0;
    MEM32(data)=id;
    if (kind==18) {
        id|=0x4000;
        MEM32(data)=id;
        fc_frame_test_value8(id>>8);
    } else fc_frame_cmp8(kind,18);

    uint32_t team=playerbody_byte(actor+0x17);
    g_esi=MEM32(sp+8);
    MEM8(data+29)=team;
    MEM8(data+28)=playerbody_byte(actor+0x18);
    uint32_t resource=MEM32(sp+4);
    MEM16(data+26)=0;
    MEM8(data+30)=0;
    MEM8(data+34)=0;
    MEM8(data+35)=0;
    MEM32(data+56)=0;
    MEM8(data+31)=0;
    MEM32(data+60)=0;
    MEM8(data+72)=0;
    MEM32(data+64)=0;
    MEM8(data+32)=0;
    MEM32(data+36)=resource;
    MEM32(data+68)=actor;
    g_ecx=playerbody_word(actor+0xac);
    uint32_t x=playerbody_word(g_esi);
    g_edi=playerbody_word(PBA_CAMERA);
    MEM32(data+8)=x;
    MEM32(data+20)=9;
    uint32_t y=playerbody_word(g_esi+4);
    MEM8(data+4)=FC_CLASS_SPLIT;
    MEM16(data+24)=1;
    MEM32(data+52)=0xa000;
    g_eax=playerbody_word(g_esi+8);
    MEM32(data+12)=y;
    MEM32(data+16)=g_eax;
    g_edx=playerbody_i8(g_ecx+0xac);
    PLAYERBODY_INVOKE(f,0x44799d,FC_ENTRY(fc_guest_viewselect),g_edx);

    /* Four trajectory arguments are already on the stack when sampling
       the speed. The fifth replaces the random call's return word. */
    g_eax=MEM32(data+52);
    g_ecx=playerbody_word(PBA_CAMERA);
    g_edx=data+40;
    MEM32(f-4)=g_eax;
    MEM32(f-8)=g_ecx;
    MEM32(f-12)=g_esi;
    MEM32(f-16)=g_edx;
    playerbody_call(0x4479b7,FC_ENTRY(fc_guest_rng_draw_primary),f-20,0);
    uint32_t jitter=g_eax&15;
    player_add(jitter,224);
    g_eax=224+jitter;
    MEM32(f-20)=g_eax;
    playerbody_call(0x4479c5,FC_ENTRY(fc_guest_higharc),f-24,5);
    g_eax=request;
    playerbody_store(PBA_CAMERA,g_edi);
    PLAYERBODY_INVOKE(f,0x4479d8,FC_ENTRY(fc_guest_createactor),g_eax);
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    player_add(request,92);
    g_esp=sp+4;
}

/* Credit only an identity match. Single-player PA consults the captain
   after a successful lookup. Multiplayer resolves the opposite slot even
   if the lookup misses. The two paths compare in opposite orders. */
static void pba_credit_loss(uint32_t f) {
    uint32_t source=playerbody_word(g_esi+PC_ACTOR_KILLER);
    g_eax=source;
    player_test(source);
    if (!source) return;
    g_eax&=FC_SOURCE_MASK;
    player_flags(FK_TEST,source,FC_SOURCE_MASK,0);
    PLAYERBODY_INVOKE(f,0x447798,FC_ENTRY(fc_guest_find_actor_by_id),g_eax);
    g_ecx=playerbody_word(PC_PLAYER_COUNT);
    int single=g_ecx==1;
    player_test(g_eax);
    if (single) {
        if (!g_eax) return;
        g_ecx=playerbody_word(PC_CAPTAIN_ACTOR);
    } else {
        uint32_t data=playerbody_word(g_esi+PC_ACTOR_PLAYER);
        g_edx=playerbody_i8(data+PC_PLAYER_INDEX)^1;
        g_ecx=playerbody_word(PC_PLAYER_ACTORS+4*g_edx);
        if (!g_eax) return;
    }
    player_test(g_ecx);
    if (!g_ecx) return;

    uint16_t killer=(uint16_t)playerbody_half(g_eax+PC_ACTOR_NUMBER);
    uint16_t target=(uint16_t)playerbody_half(g_ecx+PC_ACTOR_NUMBER);
    FcLossCredit credit=fc_loss_credit(killer,target,single);
    uint32_t a=credit.first,b=credit.second;
    g_eax=single?b:a;
    player_flags(FK_NARROW(FK_CMP,16),a<<16,b<<16,a<b);
    if (!credit.credited) return;
    uint32_t counter;
    if (single) {
        g_eax=playerbody_word(g_ecx+PC_ACTOR_CAPTAIN_STATE);
        counter=g_eax+0x3c;
    } else {
        g_ecx=playerbody_word(g_ecx+PC_ACTOR_PLAYER);
        counter=g_ecx+0x14;
    }
    uint32_t old=playerbody_half(counter);
    playerbody_store16(counter,old+1);
    player_flags(FK_NARROW(FK_INC,16),old<<16,1u<<16,0);
    if (single) {
        g_ecx=playerbody_word(PC_CAPTAIN_ACTOR);
        g_edx=playerbody_word(g_ecx+PC_ACTOR_CAPTAIN_STATE);
        playerbody_store16(g_edx+0x18,0);
    }
}

static int pba_notify_loss(uint32_t actor,uint32_t label) {
    if (!(uint8_t)label) return 0;
    uint32_t flags=playerbody_word(actor+PC_ACTOR_FLAGS);
    player_flags(FK_TEST,flags,FC_ACTOR_SKIP_BANDS,0);
    return !(flags&FC_ACTOR_SKIP_BANDS);
}

static void pba_wait_for_respawn(uint32_t f) {
    uint32_t data=playerbody_word(g_esi+PC_ACTOR_PLAYER);
    playerbody_store16(data+PC_PLAYER_RESPAWN,fc_respawn_delay((uint8_t)g_ebx));
    g_ebx=fc_wait_flags(playerbody_word(g_esi+PC_ACTOR_FLAGS),1);
    uint32_t proxy=playerbody_word(g_esi+PC_ACTOR_PROXY);
    playerbody_store(g_esi+PC_ACTOR_FLAGS,g_ebx);
    g_edx=fc_wait_flags(playerbody_word(proxy+PC_ACTOR_FLAGS),1);
    playerbody_store(proxy+PC_ACTOR_FLAGS,g_edx);

    g_ecx=playerbody_word(g_esi+PC_ACTOR_PROXY);
    g_edx=fc_frame_low16(g_edx,playerbody_half(g_esi+PC_ACTOR_MAX_HEALTH));
    playerbody_store16(g_ecx+PC_ACTOR_HEALTH,g_edx);
    g_eax=playerbody_word(g_esi+PC_ACTOR_PROXY);
    g_ecx=fc_frame_low16(g_ecx,playerbody_half(g_eax+PC_ACTOR_HEALTH));
    g_eax=fc_frame_low8(g_eax,playerbody_byte(g_esi+PC_ACTOR_BANDS));
    playerbody_store16(g_esi+PC_ACTOR_HEALTH,g_ecx);
    if (pba_notify_loss(g_esi,g_eax))
        PLAYERBODY_INVOKE(f,0x44773b,FC_ENTRY(fc_guest_healthrefresh),g_esi,0);
    g_eax=playerbody_word(g_esi+PC_ACTOR_PROXY);
    g_ecx=fc_frame_low8(g_ecx,playerbody_byte(g_eax+PC_ACTOR_BANDS));
    if (pba_notify_loss(g_eax,g_ecx))
        PLAYERBODY_INVOKE(f,0x44775c,FC_ENTRY(fc_guest_healthrefresh),g_eax,0);

    data=playerbody_word(g_esi+PC_ACTOR_PLAYER);
    g_ecx=playerbody_word(data+0x20);
    if (!g_ecx) {
        g_edx=playerbody_word(PC_MISSION_CLOCK);
        playerbody_store(data+0x20,g_edx);
    }
    data=playerbody_word(g_esi+PC_ACTOR_PLAYER);
    playerbody_store16(data+0x16,playerbody_half(data+0x16)+1);
    pba_credit_loss(f);
}

static void pba_campaign_loss(uint32_t f) {
    uint32_t phase=playerbody_word(PC_PHASE);
    player_sub(phase,FC_PHASE_LEAVE);
    if (phase!=FC_PHASE_LEAVE) PLAYERBODY_INVOKE(f,0x447838,FC_ENTRY(fc_guest_triggerexit),g_esi);
    g_ecx=playerbody_i16(g_esi+PC_ACTOR_HEALTH);
    g_edx=playerbody_word(g_esi+PC_ACTOR_PLAYER);
    PLAYERBODY_INVOKE(f,0x44784e,FC_ENTRY(fc_guest_meterupdate),g_edx,0,g_ecx);
    g_eax=playerbody_word(g_esi+PC_ACTOR_PROXY);
    /* fc_guest_forwardpilot and fc_guest_forwardactor keep only release. */
    playerbody_store(g_esi+PC_ACTOR_METHOD,0x447870);
    playerbody_store(g_eax+PC_ACTOR_METHOD,0x4478a0);
}

/* The common end call gets a zero retirement argument. Both IDs stay
   live but hidden. Assault restores health while waiting for respawn.
   Campaign replaces the methods while requesting a mission exit. */
void fc_guest_playerdeath(void) {
    uint32_t sp=g_esp,f=sp-8;
    MEM32(f+4)=g_ebx;
    MEM32(f)=g_esi;
    g_esi=MEM32(sp+4);
    uint32_t data=playerbody_word(g_esi+PC_ACTOR_PLAYER);
    uint32_t marker=playerbody_byte(data+PC_PLAYER_LOSS_MARKER);
    g_ecx=fc_frame_low8(g_ecx,marker);
    playerbody_store8(data+PC_PLAYER_LOSS_MARKER,0);
    g_ebx=!marker;
    /* Only the low byte of the argument slot changes. Its upper three
       bytes reach the common death handler intact. */
    MEM8(sp+4)=g_ebx;
    g_eax=MEM32(sp+4);
    fc_frame_test_value8(marker);
    PLAYERBODY_INVOKE(f,0x44763c,FC_ENTRY(fc_guest_actorend),g_esi,0,g_eax);
    player_test(g_eax);
    if (!g_eax) goto done;

    if ((uint8_t)g_ebx) {
        g_ecx=playerbody_word(g_esi+PC_ACTOR_PROXY);
        g_edx=playerbody_word(g_esi+0xec);
        player_add(g_ecx,PC_ACTOR_BOUND_CENTER);
        g_ecx+=PC_ACTOR_BOUND_CENTER;
        PLAYERBODY_INVOKE(f,0x447662,FC_ENTRY(fc_guest_deathpart),g_edx,g_ecx,g_esi);
        PLAYERBODY_INVOKE(f,0x447673,FC_ENTRY(fc_guest_effectrequest),g_esi,3,0,1,0);
        g_eax=playerbody_word(g_esi+PC_ACTOR_PROXY);
        PLAYERBODY_INVOKE(f,0x44768a,FC_ENTRY(fc_guest_effectrequest),g_eax,9,0,1,0);
        g_ecx=playerbody_word(PC_SESSION);
        if (playerbody_word(g_ecx+PC_SESSION_MODE)==FC_SESSION_ASSAULT) {
            player_sub(1,1);
            PLAYERBODY_INVOKE(f,0x4476a1,FC_ENTRY(fc_guest_soundevent),65,g_esi);
        }
    }

    g_ecx=FC_RECOVERY_HIDDEN;
    playerbody_store(g_esi+PC_ACTOR_ID,playerbody_word(g_esi+PC_ACTOR_ID)|FC_RECOVERY_HIDDEN);
    g_eax=playerbody_word(g_esi+PC_ACTOR_PROXY);
    playerbody_store(g_eax+PC_ACTOR_ID,playerbody_word(g_eax+PC_ACTOR_ID)|FC_RECOVERY_HIDDEN);
    g_edx=playerbody_word(PC_SESSION);
    if (playerbody_word(g_edx+PC_SESSION_MODE)==FC_SESSION_ASSAULT) pba_wait_for_respawn(f);
    else pba_campaign_loss(f);
done:
    g_esi=MEM32(f);
    g_ebx=MEM32(f+4);
    g_esp=sp+4;
}

/* Expiry consumes the entire tick, including the tick that respawns the
   actor. Only timers positive on entry are decremented. */
static int pba_countdown(uint32_t address,uint32_t delta) {
    uint16_t timer=(uint16_t)playerbody_half(address);
    FcPlayerCountdown step=fc_recovery_countdown(timer,delta);
    if (step.spent) playerbody_store16(address,step.remaining);
    return step.spent;
}

static int pba_waiting(uint32_t f) {
    g_ecx=playerbody_word(g_esi+PC_ACTOR_PLAYER);
    g_ebp=MEM32(f+112);
    pba_countdown(g_ecx+PC_PLAYER_EFFECT_TIME,g_ebp);
    g_edi=playerbody_word(g_esi+PC_ACTOR_PLAYER);
    if (!pba_countdown(g_edi+PC_PLAYER_RESPAWN,g_ebp)) return 0;
    uint32_t data=playerbody_word(g_esi+PC_ACTOR_PLAYER);
    if ((int16_t)playerbody_half(data+PC_PLAYER_RESPAWN)<=0) {
        uint32_t flags=playerbody_word(g_esi+PC_ACTOR_FLAGS);
        g_eax=playerbody_word(g_esi+PC_ACTOR_PROXY);
        g_ecx=~(uint32_t)FC_RECOVERY_WAIT;
        MEM32(f-4)=g_esi;
        g_edi=fc_wait_flags(flags,0);
        playerbody_store(g_esi+PC_ACTOR_FLAGS,g_edi);
        uint32_t proxy_flags=playerbody_word(g_eax+PC_ACTOR_FLAGS);
        g_edx=fc_wait_flags(proxy_flags,0);
        playerbody_store(g_eax+PC_ACTOR_FLAGS,g_edx);
        player_flags(FK_TEST,proxy_flags,g_ecx,0);
        playerbody_call(0x446eeb,FC_ENTRY(fc_guest_playerrespawn),f-8,1);
    }
    return 1;
}

static void pba_score_time(void) {
    uint32_t form=playerbody_i8(g_edi+PC_PLAYER_FORM);
    uint32_t elapsed=g_edi+PC_PLAYER_FORM_TIME+4*form;
    playerbody_store(elapsed,playerbody_word(elapsed)+g_ebp);
    uint32_t data=playerbody_word(g_esi+PC_ACTOR_PLAYER);
    g_edx=playerbody_word(data+0x24);
    if (g_edx) return;
    g_edx=playerbody_word(PC_SESSION);
    if ((int32_t)playerbody_word(g_edx+0x84+4*g_ecx)>0) {
        g_edx=playerbody_word(PC_MISSION_CLOCK);
        playerbody_store(data+0x24,g_edx);
    }
}

static void pba_control(uint32_t f) {
    g_eax=g_edi+PC_PLAYER_ACTIONS;
    player_sub(4,4);
    PLAYERBODY_INVOKE(f,0x446f9a,FC_ENTRY(fc_guest_write_actor_action_mask),g_eax,g_ecx);
    /* Transform reports a change through the caller's original actor slot
       and returns the amount for a separate, optional self-hit. */
    g_ecx=f+108;
    PLAYERBODY_INVOKE(f,0x446faa,FC_ENTRY(fc_guest_player_form),g_esi,g_ebp,g_ebx,g_ecx);
    g_ebx=g_eax;
    g_eax=fc_frame_low8(g_eax,MEM8(f+108));
    if (g_eax&1) {
        g_edx=playerbody_word(g_esi+PC_ACTOR_PROXY);
        g_eax=f+28;
        MEM32(f-4)=0;
        MEM32(f-8)=1;
        MEM32(f-12)=g_eax;
        player_add(g_edx,0x28);
        g_edx+=0x28;
        MEM32(f-16)=4;
        MEM32(f-20)=g_esi;
        MEM8(f+101)=0x40;
        MEM32(f+96)=g_edx;
        playerbody_call(0x446fda,FC_ENTRY(fc_guest_effectrequest),f-24,5);
        PLAYERBODY_INVOKE(f,0x446fe5,FC_ENTRY(fc_guest_soundevent),21,g_esi);
    }
    if (g_ebx) {
        MEM32(f-4)=0;
        g_edx=f+16;
        MEM32(f-8)=0;
        g_ecx=playerbody_half(g_esi+0x14);
        MEM32(f-12)=g_edx;
        MEM32(f-16)=g_esi;
        MEM32(f-20)=14;
        MEM32(f+16)=g_ecx;
        MEM8(f+22)=1;
        MEM16(f+20)=g_ebx;
        MEM32(f+24)=g_esi;
        player_test(0);
        playerbody_call(0x447015,FC_ENTRY(fc_guest_playerimpact),f-24,5);
    }
}

static void pba_active_tick(uint32_t f) {
    uint8_t move=playerbody_byte(g_esi+PC_ACTOR_MOVE_REMAINDER);
    uint8_t pose=playerbody_byte(g_esi+PC_ACTOR_POSE_REMAINDER);
    FcPlayerCadence step=fc_body_cadence(g_ebp,move,pose);
    g_ebx=step.movement;
    playerbody_store8(g_esi+PC_ACTOR_MOVE_REMAINDER,step.movement_rest);
    playerbody_store8(g_esi+PC_ACTOR_POSE_REMAINDER,step.pose_rest);
    MEM32(f+112)=step.pose;

    uint32_t session=playerbody_word(PC_SESSION);
    g_ecx=playerbody_i8(g_edi+PC_PLAYER_INDEX);
    g_edx=playerbody_word(session+PC_SESSION_MODE);
    if (g_edx==FC_SESSION_ASSAULT) pba_score_time();
    if ((int32_t)g_ecx<2) {
        if (playerbody_word(PC_PHASE)==FC_PHASE_PLAY) pba_control(f);
        /* Read after control. A slot lost during retention below is
           eligible for automatic acquisition on the next tick. */
        g_eax=playerbody_word(g_edi+PC_PLAYER_TARGET);
        if (!g_eax) {
            player_test(0);
            PLAYERBODY_INVOKE(f,0x447027,FC_ENTRY(fc_guest_lock_acquire),g_esi,FC_LOCK_AUTOMATIC);
        }
    }

    /* Refresh frame bounds before either model update. The gameplay
       state may change during those callbacks, so recheck it before fire. */
    uint32_t frame=playerbody_i16(g_esi+0x70);
    uint32_t mesh=playerbody_word(g_esi+PC_ACTOR_MODEL);
    MEM32(f-4)=g_esi+PC_ACTOR_BOUND_CENTER;
    g_eax=playerbody_word(mesh+0x34);
    g_edx=g_esi+PC_ACTOR_BASIS;
    g_ecx=frame*16+g_eax+8;
    MEM32(f-8)=g_ecx;
    MEM32(f-12)=g_edx;
    player_shift(frame<<4,(frame>>28)&1);
    playerbody_call(0x447049,FC_ENTRY(fc_guest_model_point),f-16,3);
    g_eax=playerbody_word(g_esi+PC_ACTOR_PROXY);
    PLAYERBODY_INVOKE(f,0x447059,FC_ENTRY(fc_guest_proxyupdate),g_eax,g_ebp);
    PLAYERBODY_INVOKE(f,0x447063,FC_ENTRY(fc_guest_lock_retain),g_esi,g_ebp);
    g_eax=playerbody_word(PC_PHASE);
    player_sub(g_eax,FC_PHASE_PLAY);
    if (g_eax==FC_PHASE_PLAY) PLAYERBODY_INVOKE(f,0x447077,FC_ENTRY(fc_guest_playerfire),g_esi,g_ebp);
    g_ecx=MEM32(f+112);
    PLAYERBODY_INVOKE(f,0x447086,FC_ENTRY(fc_guest_viewupdate),g_esi,g_ebp,g_ecx);
    pba_countdown(g_edi+PC_PLAYER_BLINK,g_ebp);
    pba_countdown(g_edi+PC_PLAYER_PROTECTION,g_ebp);
}

void fc_guest_playertick(void) {
    uint32_t sp=g_esp,f=sp-104;
    fc_frame_save(sp-88);
    g_esi=MEM32(sp+4);
    g_eax=playerbody_word(g_esi+PC_ACTOR_PLAYER);
    playerbody_store8(g_eax+0x2fc,0xff);
    g_edx=playerbody_word(g_esi+PC_ACTOR_PLAYER);
    g_ecx=playerbody_i16(g_esi+PC_ACTOR_HEALTH);
    player_sub(sp,88);
    PLAYERBODY_INVOKE(f,0x446e26,FC_ENTRY(fc_guest_meterupdate),g_edx,0,g_ecx);
    g_eax=fc_frame_low8(g_eax,playerbody_byte(g_esi+0xc));
    if ((uint8_t)g_eax) {
        fc_frame_test_value8(g_eax);
        PLAYERBODY_INVOKE(f,0x446e36,FC_ENTRY(fc_guest_pilotreset),g_esi);
    }
    g_eax=playerbody_word(g_esi+PC_ACTOR_PLAYER);
    uint32_t marker=playerbody_byte(g_eax+PC_PLAYER_LOSS_MARKER);
    if (marker) {
        g_ecx=sp+4;
        g_edx=g_esi+0x50;
        fc_frame_test_value8(marker);
        PLAYERBODY_INVOKE(f,0x446e5b,FC_ENTRY(fc_guest_floorquery),g_edx,0,0,g_ecx);
        g_ecx=playerbody_word(g_esi+0x54)+0x3800;
        if ((int32_t)g_eax>(int32_t)g_ecx) {
            uint32_t health=playerbody_i16(g_esi+PC_ACTOR_HEALTH);
            g_edx=health+1;
            player_flags(FK_INC,health,1,g_eax<g_ecx);
            PLAYERBODY_INVOKE(f,0x446e79,FC_ENTRY(fc_guest_playerhit),g_esi,g_edx,0);
        }
    }
    if (!pba_waiting(f)) pba_active_tick(f);
    g_eax=0;
    fc_frame_return(sp-88);
    player_add(sp-88,88);
    g_esp=sp+4;
}

/* A negative selector disables the effect entirely, including the RNG
   draw. Column selection stays before the renderer's visibility checks. */
void fc_guest_proxybeam(void) {
    uint32_t sp=g_esp,f=sp-28,start=f+4,end=f+16;
    g_eax=MEM32(sp+4);
    g_ecx=playerbody_word(g_eax+0xac);
    uint32_t selected=playerbody_byte(g_ecx+0x2fc);
    g_eax=fc_frame_low8(g_eax,selected);
    if ((int8_t)selected>=0) {
        MEM32(f)=g_esi;
        g_edx=selected*9;
        g_eax=selected*19;
        g_esi=g_ecx+0x178+76*selected;
        g_ecx=start;
        fc_frame_test_value8(selected);
        PLAYERBODY_INVOKE(f,0x448044,FC_ENTRY(fc_guest_frame_socket),g_esi,0,start);

        uint32_t axis=playerbody_word(g_esi+0x1c);
        uint32_t x=fc_body_beam_end(MEM32(start),axis);
        uint32_t y=MEM32(start+4);
        MEM32(end)=x;
        axis=playerbody_word(g_esi+0x20);
        g_eax=fc_body_beam_end(y,axis);
        g_edx=MEM32(start+8);
        MEM32(end+4)=g_eax;
        axis=playerbody_word(g_esi+0x24);
        g_ecx=fc_body_beam_end(g_edx,axis);
        MEM32(end+8)=g_ecx;
        playerbody_call(0x44808e,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);

        uint32_t column=g_eax%3;
        g_eax=end;
        MEM32(f-4)=0x48c520;
        g_ecx=start;
        MEM32(f-8)=end;
        MEM32(f-12)=start;
        g_edx=playerbody_word(0x48c540+4*column);
        playerbody_store(0x48c530,g_edx);
        player_test(0);
#ifdef FC_DESKTOP_PLAYER
        uint32_t first=MEM32(FC_DRAW_CURSOR);
#endif
        playerbody_call(0x4480b8,FC_ENTRY(fc_guest_beamstrip),f-16,3);
#ifdef FC_DESKTOP_PLAYER
        /* The flash strip extends half a tile and its tip can pass through
           a wall. Light the scene from the firing barrel's socket. */
        if (MEM32(FC_DRAW_CURSOR)==first+FC_DRAW_PACKET_BYTES)
            fc_light_emit(FC_LIGHT_FLASH,fc_light_position_at(start),0,
                          MEM32(fc_draw_colour(first,3))&0xffffff00u);
#endif
        g_esi=MEM32(f);
    }
    player_add(sp-24,24);
    g_esp=sp+4;
}

/* The cooperative marker has a quadrilateral shaft and three triangles.
   Reacquire the packet cursor for every face. Padding and unused vertex
   slots keep their previous contents. */
static void pba_arrow_packets(uint32_t points,uint32_t intensity) {
    static const uint8_t vertices[4][4]={{0,1,2,3},{4,0,5},{5,0,1},{5,1,6}};
    uint32_t depth=fc_body_arrow_depth((int16_t)MEM16(points+4),
                                         (int16_t)MEM16(points+12));
    uint32_t color=fc_body_arrow_color(intensity);
    for (unsigned face=0;face<4;++face) {
        unsigned count=face?3:4;
        g_ecx=playerbody_word(FC_DRAW_CURSOR);
        playerbody_store(FC_DRAW_CURSOR,g_ecx+FC_DRAW_PACKET_BYTES);
        playerbody_store(g_ecx,depth);
        playerbody_store8(g_ecx+4,0x38+count);
        playerbody_store8(g_ecx+6,g_ebx);
        playerbody_store(g_ecx+24,color);
        for (unsigned i=0;i<count;++i) {
            uint32_t xy=MEM32(points+8*vertices[face][i]);
            if (face==3) {
                if (i==1) g_eax=xy;
                else g_edx=xy;
            }
            playerbody_store(g_ecx+40+4*i,xy);
        }
    }
}

static void pba_arrow_direction(uint32_t f,uint32_t actor) {
    uint32_t data=playerbody_word(actor+PC_ACTOR_PLAYER);
    uint32_t y=playerbody_word(actor+PC_ACTOR_Y);
    uint32_t blend=playerbody_word(data+PC_PLAYER_FORM_BLEND);
    g_esi=playerbody_word(actor+PC_ACTOR_X);
    g_ecx=playerbody_word(actor+PC_ACTOR_Z);
    MEM32(f+120)=g_esi;
    MEM32(f+128)=g_ecx;
    g_edi=y+fc_body_arrow_height(blend);
    MEM32(f+124)=g_edi;
    uint32_t slot=playerbody_i8(data+PC_PLAYER_INDEX);
    uint32_t peer=playerbody_word(PC_PLAYER_ACTORS+4-4*slot);
    uint32_t peer_x=playerbody_word(peer+PC_ACTOR_X);
    uint32_t peer_z=playerbody_word(peer+PC_ACTOR_Z);
    g_edx=peer_x-g_esi;
    g_eax=peer_z-g_ecx;
    player_sub(peer_z,g_ecx);
    PLAYERBODY_INVOKE(f,0x447e8c,FC_ENTRY(fc_guest_heading),g_eax,g_edx);
    g_ecx=f+84;
    uint32_t yaw=g_eax;
    g_eax=(uint32_t)((int32_t)yaw>>12);
    player_shift(g_eax,(yaw>>11)&1);
    PLAYERBODY_INVOKE(f,0x447ea1,FC_ENTRY(fc_guest_localbasis),g_eax,0,0,g_ecx);
}

void fc_guest_proxyglow(void) {
    uint32_t sp=g_esp,f=sp-180;
    g_eax=playerbody_word(PC_PLAYER_COUNT);
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    if ((int32_t)g_eax<=1) goto done;
    g_eax=playerbody_word(PC_SESSION);
    g_ecx=playerbody_word(g_eax+PC_SESSION_MODE);
    if (g_ecx) goto done;
    g_ecx=f+12;
    g_edx=f+72;
    player_test(0);
    PLAYERBODY_INVOKE(f,0x447e11,FC_ENTRY(fc_guest_rangemix),g_edx,g_ecx);
    g_eax=MEM32(f+12);
    if (!g_eax) goto done;

    pba_arrow_direction(f,MEM32(sp+4));
    g_edx=f+132;
    g_eax=f+84;
    PLAYERBODY_INVOKE(f,0x447eb6,FC_ENTRY(fc_guest_modelview),g_eax,g_edx);
    g_ecx=f+16;
    g_edx=f+132;
    PLAYERBODY_INVOKE(f,0x447ed2,FC_ENTRY(fc_guest_model_local),g_edx,0x48c4e8,g_ecx,7);
    g_eax=f+16;
    PLAYERBODY_INVOKE(f,0x447ee4,FC_ENTRY(fc_guest_clipcenter),g_eax,0x400);
    g_ebx=fc_frame_low8(g_ebx,2);
    if ((uint8_t)g_eax!=2) goto done;
    g_ecx=f+76;
    g_edx=f+16;
    fc_frame_cmp8(g_eax,2);
    PLAYERBODY_INVOKE(f,0x447f02,FC_ENTRY(fc_guest_projectpoints),g_edx,g_ecx,7);
    pba_arrow_packets(f+16,MEM32(f+12));
done:
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    player_add(sp-168,168);
    g_esp=sp+4;
}

/* Bind the player's palette offset for the body, proxy and two equipment
   models. The final visual model and the cooperative marker use the default. */
static void pba_draw_models(uint32_t f,int blinking) {
    MEM32(f-4)=blinking?(playerbody_word(PC_MISSION_CLOCK)>>2)&63:playerbody_byte(g_ebx+0x93);
    g_eax=playerbody_byte(g_ebx+0x92);
    MEM32(f-8)=g_eax;
    player_test(0);
    playerbody_call(0x447bee,FC_ENTRY(fc_guest_uvpair),f-12,2);

    g_eax=playerbody_word(g_edi+PC_PLAYER_FORM_BLEND);
    uint32_t mask=fc_body_mesh_mask(g_eax,0);
    if (g_eax==FC_FORM_UNIT) player_sub(g_eax,FC_FORM_UNIT);
    else player_test(mask);
    g_ecx=g_ebx+0x24;
    g_edx=g_ebx+0x28;
    PLAYERBODY_INVOKE(f,0x447c1d,FC_ENTRY(fc_guest_admitmodel),g_edx,g_ecx,mask);
    g_ecx=playerbody_word(g_edi+PC_PLAYER_FORM_BLEND);
    g_eax=fc_body_mesh_mask(g_ecx,1);
    g_esi=g_ebp+0x24;
    player_add(g_ebp,0x28);
    g_ebp+=0x28;
    PLAYERBODY_INVOKE(f,0x447c4c,FC_ENTRY(fc_guest_admitmodel),g_ebp,g_esi,g_eax);
    g_eax=g_edi+0x178;
    PLAYERBODY_INVOKE(f,0x447c5e,FC_ENTRY(fc_guest_admitmodel),g_eax,g_esi,1);
    g_ecx=g_edi+0x1c4;
    PLAYERBODY_INVOKE(f,0x447c70,FC_ENTRY(fc_guest_admitmodel),g_ecx,g_esi,1);
    PLAYERBODY_INVOKE(f,0x447c7c,FC_ENTRY(fc_guest_uvpair),0,0);
    player_add(g_edi,0x210);
    g_edi+=0x210;
    PLAYERBODY_INVOKE(f,0x447c8e,FC_ENTRY(fc_guest_admitmodel),g_edi,g_esi,1);
    PLAYERBODY_INVOKE(f,0x447c97,FC_ENTRY(fc_guest_proxyglow),g_ebx);
}

static uint32_t pba_animation_byte(uint32_t mesh,uint32_t offset) {
    uint32_t model=playerbody_word(mesh);
    uint32_t animation=playerbody_word(model+8);
    return playerbody_byte(animation+offset);
}

static void pba_glow_center(uint32_t f) {
    uint32_t relative=f+28,rotated=f+40,point=f+20;
    uint32_t camera=playerbody_word(PBA_CAMERA);
    uint32_t x=MEM32(relative);
    uint32_t origin_x=playerbody_word(camera+0x7c);
    uint32_t y=MEM32(relative+4);
    MEM32(relative)=x-origin_x;
    uint32_t origin_y=playerbody_word(camera+0x80);
    uint32_t z=MEM32(relative+8);
    MEM32(relative+4)=y-origin_y;
    uint32_t origin_z=playerbody_word(camera+0x84);
    player_sub(z,origin_z);
    MEM32(f-4)=1;
    MEM32(relative+8)=z-origin_z;
    g_eax=camera+0x28;
    g_edx=rotated;
    g_ecx=relative;
    MEM32(f-8)=rotated;
    MEM32(f-12)=relative;
    MEM32(f-16)=g_eax;
    playerbody_call(0x447d30,FC_ENTRY(fc_guest_transform_many),f-20,4);

    x=MEM32(rotated);
    y=MEM32(rotated+4);
    z=MEM32(rotated+8);
    MEM16(point)=(int32_t)x>>4;
    g_edx=point;
    g_eax=(uint32_t)((int32_t)y>>4);
    g_ecx=(uint32_t)((int32_t)z>>4);
    player_shift(g_ecx,(z>>3)&1);
    MEM32(f-4)=0x400;
    MEM32(f-8)=point;
    MEM16(point+2)=g_eax;
    MEM16(point+4)=g_ecx;
    playerbody_call(0x447d66,FC_ENTRY(fc_guest_clipradius),f-12,2);
}

/* Both sockets sample the current animation. The second sample only
   receives its half-cycle offset if the first fan was requested. */
static void pba_draw_glows(uint32_t f) {
    g_esi=pba_animation_byte(g_edi,12);
    g_ebp=0;
    for (g_ebx=0;g_ebx<2;++g_ebx) {
        g_ecx=pba_animation_byte(g_edi,13);
        playerbody_store8(0x48c4e2,0);
        playerbody_store8(0x48c4e3,0);
        uint32_t level=fc_body_glow_level(g_esi,g_ecx,g_ebp);
        g_edx=f+28;
        MEM32(f-4)=g_edx;
        playerbody_store8(0x48c4e1,level);
        g_eax=playerbody_byte(0x48c4e4+g_ebx);
        MEM32(f-8)=g_eax;
        MEM32(f-12)=g_edi;
        player_test(0);
        playerbody_call(0x447cec,FC_ENTRY(fc_guest_frame_socket),f-16,3);
#ifdef FC_DESKTOP_PLAYER
        /* Projection overwrites the world position with the camera offset. */
        struct fc_light_position socket=fc_light_position_at(f+28);
#endif
        pba_glow_center(f);
        if ((uint8_t)g_eax!=2) continue;
        fc_frame_cmp8(g_eax,2);
        g_eax=f+19;
        g_ecx=f+20;
        PLAYERBODY_INVOKE(f,0x447d7e,FC_ENTRY(fc_guest_projectpoints),g_ecx,g_eax,1);
        g_edx=playerbody_word(0x4a2bf8);
        g_eax=playerbody_word(0x48c4e0);
        g_ecx=f+20;
#ifdef FC_DESKTOP_PLAYER
        uint32_t first=MEM32(FC_DRAW_CURSOR);
#endif
        PLAYERBODY_INVOKE(f,0x447da3,FC_ENTRY(fc_guest_glowfan),g_ecx,g_eax,g_edx,4,64,512,0);
#ifdef FC_DESKTOP_PLAYER
        if (MEM32(FC_DRAW_CURSOR)>first)
            fc_light_emit(FC_LIGHT_BEACON,socket,0,MEM32(fc_draw_colour(first,0)));
#endif
        g_edx=g_esi>>1;
        g_ebp+=g_edx;
    }
}

void fc_guest_proxydraw(void) {
    uint32_t sp=g_esp,f=sp-52;
    MEM32(f+12)=g_ebx;
    MEM32(f+8)=g_ebp;
    g_ebp=MEM32(sp+4);
    MEM32(f+4)=g_edi;
    g_ebx=playerbody_word(g_ebp+PC_PROXY_OWNER);
    g_edi=playerbody_word(g_ebx+PC_ACTOR_PLAYER);
    if ((int16_t)playerbody_half(g_edi+PC_PLAYER_RESPAWN)<=0) {
        int blinking=(int16_t)playerbody_half(g_edi+PC_PLAYER_BLINK)>0;
        MEM32(f)=g_esi;
        pba_draw_models(f,blinking);
        pba_draw_glows(f);
        player_sub(g_ebx,2);
        g_eax=MEM32(sp+4);
        g_ecx=playerbody_word(g_eax+PC_PROXY_OWNER);
        PLAYERBODY_INVOKE(f,0x447dc6,FC_ENTRY(fc_guest_proxybeam),g_ecx);
        g_esi=MEM32(f);
    }
    g_edi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_ebx=MEM32(f+12);
    player_add(sp-36,36);
    g_esp=sp+4;
}
