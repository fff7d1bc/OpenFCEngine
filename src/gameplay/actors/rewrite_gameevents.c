/* Gameplay event adapters. Values are 32-bit guest words and addresses.
 * Direct entries use the actor's current slot and the caller's saved frame.
 * Calls remain explicit because their writes can affect the next decision. */
#include "rewrite_teleport_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "rendering/hud/rewrite_radio_layout.h"
#include "math/native_integer.h"
#include "native_hinge.h"
#include "actor_class.h"
#include "gameplay/combat/native_health.h"
#include "rewrite_gameevents_frame.h"
#include "rewrite_hinge_frame.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "gameplay/weapons/rewrite_pulse_layout.h"
#include "rendering/effects/rewrite_dome_layout.h"

enum ThirteenAction {
    THIRTEEN_SIZE,THIRTEEN_INIT,THIRTEEN_ANIMATE,THIRTEEN_IGNORE_PACKET,
    THIRTEEN_PLAYER,THIRTEEN_IGNORE_IMPACT,THIRTEEN_COMMON
};

/* Packet and impact share the same response but leave distinct values in ECX. */
static enum ThirteenAction thirteen_method(uint32_t method) {
    switch (method) {
    case FC_ACTOR_SIZE_METHOD: return THIRTEEN_SIZE;
    case FC_ACTOR_INIT_METHOD: return THIRTEEN_INIT;
    case 6: return THIRTEEN_ANIMATE;
    case FC_HIT_PACKET: return THIRTEEN_IGNORE_PACKET;
    case 10: return THIRTEEN_PLAYER;
    case FC_HIT_IMPACT: return THIRTEEN_IGNORE_IMPACT;
    default: return THIRTEEN_COMMON;
    }
}

static void thirteen_action(uint32_t f,enum ThirteenAction action) {
    switch (action) {
    case THIRTEEN_SIZE:
        g_eax=180;
        break;
    case THIRTEEN_INIT:
        g_edx=MEM32(f+32);
        g_eax=MEM32(f+28);
        g_ecx=MEM32(f+24);
        EV_CALL(f,0x41ccd0,FC_ENTRY(fc_guest_class_13_init),g_ecx,g_eax,g_edx);
        break;
    case THIRTEEN_IGNORE_PACKET:
    case THIRTEEN_IGNORE_IMPACT:
        player_test(g_eax=0);
        break;
    case THIRTEEN_PLAYER: {
        g_edx=MEM32(f+28);
        uint32_t type=ev_byte(g_edx+22);
        fc_frame_cmp8(type,1);
        g_eax=(type==1);
        break;
    }
    case THIRTEEN_ANIMATE:
        g_eax=ev_word(g_esi+40);
        g_edi=g_esi+40;
        player_test(g_ecx=ev_word(g_eax+16));
        if (g_ecx) {
            g_ecx=g_esi+160;
            EV_CALL(f,0x41cd0e,FC_ENTRY(fc_guest_clip_step),g_esi,g_ecx,g_ebx,0);
            g_edx=ev_i16(g_esi+172);
            EV_CALL(f,0x41cd1f,FC_ENTRY(fc_guest_frame_bounds),g_edi,g_edx);
        }
        /* fall through */
    case THIRTEEN_COMMON:
        g_eax=MEM32(f+32);
        EV_CALL(f,0x41cd2f,FC_ENTRY(fc_guest_common_actor_method),g_ebp,g_esi,g_ebx,g_eax);
        break;
    }
    ev_done4(f);
}

void fc_guest_class_13_method(void) {
    uint32_t f=ev_save4();
    g_ebx=MEM32(f+28);
    g_ebp=MEM32(f+20);
    g_esi=MEM32(f+24);
    g_eax=g_ebp-1;
    player_sub(g_eax,13);
    enum ThirteenAction action=THIRTEEN_COMMON;
    if (g_eax<=13) {
        player_test(0);
        action=thirteen_method(g_ebp);
        g_ecx=action;
        FC_SWITCH(0x41cd3c+4*g_ecx);
    }
    thirteen_action(f,action);
}

void fc_guest_resume_class_13_method_0(void) { thirteen_action(g_esp,THIRTEEN_SIZE); }
void fc_guest_resume_class_13_method_1(void) { thirteen_action(g_esp,THIRTEEN_INIT); }
void fc_guest_resume_class_13_method_2(void) { thirteen_action(g_esp,THIRTEEN_IGNORE_PACKET); }
void fc_guest_resume_class_13_method_3(void) { thirteen_action(g_esp,THIRTEEN_PLAYER); }
void fc_guest_resume_class_13_method_4(void) { thirteen_action(g_esp,THIRTEEN_ANIMATE); }
void fc_guest_resume_class_13_method_5(void) { thirteen_action(g_esp,THIRTEEN_COMMON); }

/* Authored layer 0/1 means the upper/lower surface. Higher layers are
 * indexed from zero. The surface height is added to the authored offset. */
void fc_guest_class_13_init(void) {
    uint32_t sp=g_esp,f=sp-12;
    g_eax=MEM32(sp+12);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_esi=MEM32(sp+4);
    g_edi=MEM32(sp+8);
    EV_CALL(f,0x41cd84,FC_ENTRY(fc_guest_common_actor_method),2,g_esi,g_edi,g_eax);
    g_ecx=ev_word(g_esi+40);
    player_test(g_eax=ev_word(g_ecx+16));
    if (g_eax) {
        g_edx=g_esi+160;
        EV_CALL(f,0x41cda2,FC_ENTRY(fc_guest_clip_initialize),g_eax,g_edx,1,0);
    }
    g_edi=ev_word(g_edi+8);
    g_ebx=g_esi+44;
    g_eax=ev_i16(g_edi+40);
    EV_CALL(f,0x41cdba,FC_ENTRY(fc_guest_worldbasis),g_eax,0,0,g_ebx);
    uint32_t layer=ev_i16(g_edi+42);
    if (!layer) player_test(g_eax=UINT32_MAX);
    else {
        player_sub(layer,layer==1?1:2);
        g_eax=layer==1?0xfffffffeu:layer-2;
    }
    g_ecx=g_esi+80;
    EV_CALL(f,0x41cde3,FC_ENTRY(fc_guest_floorshift),g_ecx,g_eax);
    uint32_t offset=ev_word(g_edi+36);
    g_ecx=ev_i16(g_esi+112);
    ev_put(g_esi+84,offset+g_eax);
    ev_put(g_esi+36,ev_word(g_esi+36)|0xa00000u);
    g_edx=ev_word(g_esi+40);
    g_ecx=ev_shift4(g_ecx);
    g_eax=ev_word(g_edx+52);
    g_ecx+=g_eax+8;
    EV_CALL(f,0x41ce16,FC_ENTRY(fc_guest_model_point),g_ebx,g_ecx,g_esi+92);
    player_test(g_eax=0);
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* A class-18 proxy owns a reference to the actual subject. Publish the
 * destination vector before resolving its new bound centre. */
void fc_guest_teleport_contact(void) {
    uint32_t sp=g_esp,f=sp-8;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_esi=MEM32(sp+8);
    if (ev_byte(g_esi+PC_ACTOR_CLASS)==FC_CLASS_PLAYER_PROXY) g_esi=ev_word(g_esi+PC_PROXY_OWNER);
    g_edi=MEM32(sp+4);
    ev_copy_words(g_esi+PC_ACTOR_X,g_edi+PC_TELEPORT_DEST_X,2);
    uint32_t z=ev_word(g_edi+PC_TELEPORT_DEST_Z);
    g_edx=ev_i16(g_esi+PC_ACTOR_FRAME);
    ev_put(g_esi+PC_ACTOR_Z,z);
    g_eax=ev_word(g_esi+PC_ACTOR_MODEL);
    g_ecx=ev_word(g_eax+PC_MODEL_CONTACT_BOXES);
    g_edx=ev_shift4(g_edx)+g_ecx+PC_BOX_FIRST;
    g_eax=g_esi+PC_ACTOR_BASIS;
    EV_CALL(f,0x41f46d,FC_ENTRY(fc_guest_model_point),g_eax,g_edx,g_esi+PC_ACTOR_BOUND_CENTER);
    /* Recheck the relocated actor after updating its bounds. A player gets
       the flash in their own view before the teleporter's hit script runs. */
    if (ev_byte(g_esi+PC_ACTOR_CLASS)==FC_CLASS_PLAYER) {
        g_ecx=ev_word(g_esi+PC_ACTOR_PLAYER);
        g_edx=ev_i8(g_ecx+PC_PLAYER_INDEX);
        ev_put16(pc_player_flash(g_edx),PC_TELEPORT_FLASH_LEVEL);
    }
    g_eax=ev_word(g_edi+PC_ACTOR_HIT_SCRIPT);
    if (g_eax) {
        g_ecx=fc_frame_low16(g_ecx,ev_half(g_esi+PC_ACTOR_NUMBER));
        player_flags(FK_TEST,g_ecx,0x7fff,0);
        g_ecx&=0x7fff;
        EV_CALL(f,0x41f4ac,FC_ENTRY(fc_guest_mission_expression),g_eax,0,g_ecx,g_edi);
    }
    player_test(g_eax=0);
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* First reject world-space separations in X, Z, Y order. The narrower
 * test uses a transformed offset relative to the attachment origin.
 * A client's local vector is also the transform's destination. */
void fc_guest_attached_trigger_overlaps_actor(void) {
    uint32_t sp=g_esp,f=sp-56;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    g_esi=MEM32(sp+4);
    g_edi=MEM32(sp+8);
    uint32_t radius=ev_i16(g_esi+PC_ACTOR_RADIUS);
    radius=(radius+ev_i16(g_edi+PC_ACTOR_RADIUS))<<4;
    g_edx=ev_word(g_edi+PC_ACTOR_BOUND_CENTER);
    uint32_t difference=ev_word(g_esi+PC_ACTOR_BOUND_CENTER)-g_edx;
    g_edx=fc_asr32(difference,31);
    g_ecx=fc_magnitude32(difference);
    g_eax=0;
    if ((int32_t)g_ecx>(int32_t)radius) goto done;
    uint32_t own_z=ev_word(g_esi+PC_ACTOR_CENTER_Z);
    difference=own_z-ev_word(g_edi+PC_ACTOR_CENTER_Z);
    g_edx=fc_asr32(difference,31);
    g_ecx=fc_magnitude32(difference);
    if ((int32_t)g_ecx>(int32_t)radius) goto done;
    uint32_t own_y=ev_word(g_esi+PC_ACTOR_CENTER_Y);
    difference=own_y-ev_word(g_edi+PC_ACTOR_CENTER_Y);
    g_edx=ev_i16(g_esi+PC_ACTOR_HEIGHT);
    g_ecx=ev_i16(g_edi+PC_ACTOR_HEIGHT);
    g_edx=(g_edx+g_ecx)<<4;
    uint32_t gap=fc_magnitude32(difference);
    if ((int32_t)gap>(int32_t)g_edx) goto done;
    player_sub(gap,g_edx);
    g_edx=f+20;
    g_eax=g_edi+PC_ACTOR_BASIS;
    EV_CALL(f,0x41f987,FC_ENTRY(fc_guest_transpose),g_eax,g_edx);
    uint32_t x=ev_word(g_edi+PC_ACTOR_BOUND_CENTER);
    uint32_t x0=ev_word(g_esi+PC_ACTOR_X);
    uint32_t y0=ev_word(g_esi+PC_ACTOR_Y);
    uint32_t y=ev_word(g_edi+PC_ACTOR_CENTER_Y);
    MEM32(f+8)=x-x0;
    uint32_t z0=ev_word(g_esi+PC_ACTOR_Z);
    uint32_t z=ev_word(g_edi+PC_ACTOR_CENTER_Z);
    player_sub(z,z0);
    MEM32(f+12)=y-y0;
    MEM32(f+16)=z-z0;
    g_ecx=g_edx=f+8;
    g_eax=f+20;
    EV_CALL(f,0x41f9c2,FC_ENTRY(fc_guest_transform_one),g_eax,g_edx,g_ecx);
    g_eax=0;
    g_edx=ev_i16(g_edi+PC_ACTOR_RADIUS);
    g_ecx=ev_i16(g_esi+PC_TRIGGER_HALF_X)+g_edx;
    if ((int32_t)fc_magnitude32(fc_asr32(MEM32(f+8),4))>(int32_t)g_ecx) goto done;
    g_ecx=ev_i16(g_esi+PC_TRIGGER_HALF_Z)+g_edx;
    if ((int32_t)fc_magnitude32(fc_asr32(MEM32(f+16),4))>(int32_t)g_ecx) goto done;
    g_edx=ev_i16(g_esi+PC_TRIGGER_HALF_Y);
    g_edx+=ev_i16(g_edi+PC_ACTOR_HEIGHT);
    g_ecx=(int32_t)fc_magnitude32(fc_asr32(MEM32(f+12),4))<=(int32_t)g_edx;
    g_eax=g_ecx;
done:
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    player_add(sp-48,48);
    g_esp=sp+4;
}

/* Class 38 looks up its carrier once, by the number in the definition.
 * After that the same field holds a live ID. A recycled address must not
 * make the trigger follow the new occupant, even for the same number. */
void fc_guest_follow_trigger_carrier(void) {
    uint32_t sp=g_esp,f=sp-12;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(f)=g_edi;
    g_ebx=MEM32(sp+4);
    g_esi=0xfffffffdu;
    uint32_t pending=ev_byte(g_ebx+PC_TRIGGER_PENDING);
    if (pending) {
        fc_frame_test8(pending,pending);
        g_eax=ev_word(g_ebx+PC_TRIGGER_CARRIER_NUMBER);
        ev_put8(g_ebx+PC_TRIGGER_PENDING,0);
        EV_CALL(f,0x41fa74,FC_ENTRY(fc_guest_find_actor_by_number),g_eax);
        if (g_eax) {
            g_ecx=ev_word(g_eax+PC_ACTOR_ID);
            ev_put(g_ebx+PC_TRIGGER_CARRIER,g_eax);
            ev_put(g_ebx+PC_TRIGGER_CARRIER_ID,g_ecx);
        } else ev_put(g_ebx+PC_TRIGGER_CARRIER_ID,g_esi);
    }
    g_eax=ev_word(g_ebx+PC_TRIGGER_CARRIER);
    if (g_eax) {
        g_edx=ev_word(g_eax+PC_ACTOR_ID);
        g_ecx=ev_word(g_ebx+PC_TRIGGER_CARRIER_ID);
    }
    if (!g_eax || g_edx!=g_ecx) {
        uint32_t identity=ev_word(g_ebx+PC_TRIGGER_CARRIER_ID);
        player_sub(identity,g_esi);
        if (identity!=g_esi) ev_put(g_ebx+PC_TRIGGER_CARRIER_ID,g_esi);
    } else {
        ev_copy_words(g_ebx+PC_ACTOR_BASIS,g_eax+PC_ACTOR_BASIS,9);
        g_edi=g_ebx+PC_ACTOR_X;
        g_esi=g_ebx+PC_ACTOR_X;
        g_ecx=ev_byte(g_ebx+PC_TRIGGER_POINT);
        if ((int8_t)g_ecx<0) {
            ev_copy_words(g_esi,g_eax+PC_ACTOR_X,3);
        } else {
            player_add(g_eax,PC_ACTOR_MODEL);
            g_eax+=PC_ACTOR_MODEL;
            EV_CALL(f,0x41fae8,FC_ENTRY(fc_guest_frame_socket),g_eax,g_ecx,g_esi);
        }
        g_edx=ev_word(g_esi);
        g_eax=ev_word(g_esi+4);
        g_ecx=ev_word(g_esi+8);
        player_add(g_ebx,PC_ACTOR_BOUND_CENTER);
        ev_put(g_ebx+PC_ACTOR_BOUND_CENTER,g_edx);
        ev_put(g_ebx+PC_ACTOR_CENTER_Y,g_eax);
        ev_put(g_ebx+PC_ACTOR_CENTER_Z,g_ecx);
    }
    g_edi=MEM32(f);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Class 21. EBP holds the part through the final flag store. As in
 * socket_bind, the last child argument is pushed before a guest read
 * that can alias that slot. Pop all three together after the call. */
static void socket_centre(uint32_t f) {
    g_ecx=ev_i16(g_ebp+PC_ACTOR_FRAME);
    g_edx=ev_word(g_ebp+PC_ACTOR_MODEL);
    ev_put(g_ebp+PC_ACTOR_FLAGS,g_eax);
    MEM32(f-4)=g_ebp+PC_ACTOR_BOUND_CENTER;
    g_ebp+=PC_ACTOR_BASIS;
    g_eax=ev_word(g_edx+PC_MODEL_CONTACT_BOXES);
    g_ecx=ev_shift4(g_ecx)+g_eax+PC_BOX_FIRST;
    MEM32(f-8)=g_ecx;
    MEM32(f-12)=g_ebp;
    ev_invoke(f-12,0x4256de,FC_ENTRY(fc_guest_model_point),0,NULL);
    fc_frame_drop_words(3);
    ev_done4(f);
}

static void socket_state(uint32_t f) {
    uint32_t address=g_ebp+PC_ACTOR_FLAGS;
    FcSocketFlags flags=ev_socket_flags(ev_word(address),g_ebx);
    g_edi=flags.first;
    ev_put(address,g_edi);
    g_ecx=g_edi;
    if (flags.attached) {
        g_ecx=flags.linked;
        ev_put(address,g_ecx);
    }
    uint32_t current=flags.clear_lock_loss ? ev_word(address) : g_ecx;
    g_eax=ev_socket_lock_flags(current,flags.clear_lock_loss);
    socket_centre(f);
}

static void socket_position(uint32_t f) {
    ev_put16(g_ebp+PC_HINGE_PITCH,g_edx);
    int32_t speed=(int32_t)ev_word(g_esi+PC_HINGE_DEF_SPEED);
    ev_put(g_ebp+PC_HINGE_RATE,ev_socket_rate(speed));
    g_esi+=PC_HINGE_DEF_POSITION;
    ev_copy_words(g_ebp+PC_ACTOR_X,g_esi,3);
    if (g_ebx&FC_HINGE_NO_WEAPON) {
        ev_put8(g_ebp+PC_HINGE_SELECTOR,0);
    } else {
        /* The weapon comes from the original parent. Reload the saved
           argument for the script only after the forward copy. */
        enum { WEAPON_BYTES=PC_MOTION_ANIMATION-PC_HINGE_WEAPON };
        g_esi=g_edi+PC_HINGE_WEAPON;
        ev_copy_words(g_ebp+PC_HINGE_WEAPON,g_esi,WEAPON_BYTES/4);
        g_esi+=WEAPON_BYTES;
        uint32_t parent=MEM32(f+28);
        ev_put(g_ebp+PC_ACTOR_EVENT_SCRIPT,ev_word(parent+PC_ACTOR_EVENT_SCRIPT));
    }
    socket_state(f);
}

static void socket_heading(uint32_t f) {
    ev_put8(g_ebp+PC_HINGE_LATCH,FC_HINGE_IDLE);
    ev_put(g_ebp+PC_ACTOR_REMAINS,g_edx);
    FcSocketHeading heading=ev_socket_heading((int16_t)ev_half(g_esi+PC_HINGE_DEF_HEADING));
    if (heading.limit_yaw) {
        uint32_t high=g_ebp+PC_HINGE_FLAGS_HIGH;
        ev_put8(high,ev_byte(high)|(FC_HINGE_LIMIT_YAW>>8));
    }
    g_ebx=fc_frame_low16(g_ebx,ev_half(g_ebp+PC_HINGE_FLAGS));
    ev_put16(g_ebp+PC_HINGE_HOME,heading.home);
    ev_put8(g_ebp+PC_HINGE_SOCKET,ev_byte(g_esi+PC_HINGE_DEF_SOCKET));
    uint32_t yaw=g_edx;
    /* Fixed yaw seeds the initial angle even on a speed hinge. The
       live parent selects world space. EDI still supplies the angle. */
    if (g_ebx&FC_HINGE_FIXED_YAW) {
        yaw=heading.home;
        uint32_t parent=ev_word(g_ebp+PC_HINGE_PARENT);
        if (ev_byte(parent+PC_PARENT_FLAGS+1)&(FC_HINGE_PARENT_WORLD>>8)) {
            yaw=fc_hinge_angle(yaw,ev_half(g_edi+PC_PARENT_YAW));
            ev_put16(g_ebp+PC_HINGE_HOME,yaw);
        }
    }
    ev_put16(g_ebp+PC_HINGE_YAW,yaw);
    socket_position(f);
}

static void socket_empty(uint32_t f) {
    /* An absent model still reaches the final model-relative access.
     * The isolated PC proof requires a separate low-page sentinel.
     * Keep the guest read and never substitute a different model. */
    uint32_t position=g_esi+PC_HINGE_DEF_POSITION;
    ev_put(g_ebp+PC_ACTOR_MODEL,g_edx);
    ev_put(g_ebp+PC_ACTOR_BOUND_CENTER,ev_word(position));
    g_ebx=ev_word(position+4);
    ev_put(g_ebp+PC_ACTOR_CENTER_Y,g_ebx);
    g_eax=ev_word(position+8);
    ev_put(g_ebp+PC_ACTOR_VOLUME_RADIUS,g_edx);
    ev_put(g_ebp+PC_ACTOR_CENTER_Z,g_eax);
    socket_heading(f);
}

static void socket_bind(uint32_t f) {
    g_ecx=fc_frame_low16(g_ecx,ev_byte(g_esi+PC_HINGE_DEF_FLAGS));
    ev_put16(g_ebp+PC_HINGE_FLAGS,g_ecx);
    g_edi=ev_word(g_esi+PC_HINGE_DEF_PARENT);
    ev_put(g_ebp+PC_HINGE_PARENT,g_edi);
    g_eax=ev_word(g_esi+PC_HINGE_DEF_MODEL_SLOT);
    /* Reuse the caller's third argument for the parent. */
    MEM32(f+28)=g_edi;
    if (g_eax==g_edx) {
        socket_empty(f);
        return;
    }
    player_sub(g_eax,g_edx);
    MEM32(f-4)=g_edx;
    g_edx=ev_word(g_eax);
    g_ebx=g_ebp+PC_ACTOR_MODEL;
    MEM32(f-8)=g_edx;
    MEM32(f-12)=g_ebx;
    ev_invoke(f-12,0x42557e,FC_ENTRY(fc_guest_framepose),0,NULL);
    fc_frame_drop_words(3);
    g_eax=ev_word(g_ebx);
    player_test(g_eax=ev_word(g_eax+PC_MODEL_ANIMATIONS));
    if (g_eax) {
        g_ecx=g_ebp+PC_MOTION_ANIMATION;
        EV_CALL(f,0x42559b,FC_ENTRY(fc_guest_clip_initialize),g_eax,g_ecx,1,0);
    }
    g_edx=0;
    socket_heading(f);
}

void fc_guest_initsocket(void) {
    uint32_t f=ev_save4();
    g_eax=MEM32(f+28);
    g_ebp=MEM32(f+20);
    g_esi=MEM32(f+24);
    EV_CALL(f,0x425545,FC_ENTRY(fc_guest_common_actor_method),FC_ACTOR_INIT_METHOD,g_ebp,g_esi,g_eax);
    g_esi=ev_word(g_esi+PC_HINGE_DEFINITION);
    g_edx=0;
    socket_bind(f);
}
void fc_guest_resume_initsocket_0(void) { socket_bind(g_esp); }
void fc_guest_resume_initsocket_1(void) { socket_heading(g_esp); }
void fc_guest_resume_initsocket_2(void) { socket_position(g_esp); }
void fc_guest_resume_initsocket_3(void) { socket_state(g_esp); }
void fc_guest_resume_initsocket_4(void) { socket_centre(g_esp); }
void fc_guest_resume_initsocket_5(void) { socket_empty(g_esp); }

/* The movie owner chooses the current revision. Once acquired, every
 * tile of the projected 3 by 5 grid uses that same buffer pointer. */
static void video_grid(uint32_t f) {
    player_add(g_esi,168);
    g_esi+=168;
    g_ecx=f+84;
    g_edx=f+36;
    EV_CALL(f,0x430c74,FC_ENTRY(fc_guest_model_local),g_edx,g_esi,g_ecx,15);
    g_eax=f+20;
    g_ecx=f+84;
    EV_CALL(f,0x430c88,FC_ENTRY(fc_guest_projectpoints),g_ecx,g_eax,15);
    ev_invoke(f,0x430c90,FC_ENTRY(fc_guest_streampalette),0,NULL);
    g_ebx=g_eax;
    player_test(g_esi=g_edi=0);
    do {
        g_edx=f+20;
        g_eax=f+84;
        EV_CALL(f,0x430ca8,FC_ENTRY(fc_guest_gridtile),g_ebx,g_esi,g_edi,g_eax,g_edx);
        g_ecx=f+20;
        g_edx=f+84;
        g_eax=g_edi+1;
        player_add(g_esi,32);
        g_esi+=32;
        EV_CALL(f,0x430cc3,FC_ENTRY(fc_guest_gridtile),g_ebx,g_esi,g_eax,g_edx,g_ecx);
        g_edi+=3;
        g_esi+=32;
        player_sub(g_edi,9);
    } while ((int32_t)g_edi<=9);
}

void fc_guest_drawvideo(void) {
    uint32_t sp=g_esp,f=sp-204;
    g_eax=ev_word(PC_RADIO_FRAME);
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    if (g_eax) {
        player_test(g_eax);
        g_esi=MEM32(sp+4);
        g_eax=f+36;
        g_ecx=g_esi+44;
        EV_CALL(f,0x430be6,FC_ENTRY(fc_guest_modelview),g_ecx,g_eax);
        uint32_t x=MEM32(f+72),y=MEM32(f+76),z=MEM32(f+80);
        MEM16(f+12)=(uint16_t)fc_asr32(x,4);
        g_edx=ev_i16(g_esi+162)<<4;
        MEM16(f+14)=(uint16_t)fc_asr32(y,4);
        g_eax=f+12;
        g_ecx=fc_asr32(z,4);
        player_shift(g_ecx,(z>>3)&1);
        MEM16(f+16)=(uint16_t)g_ecx;
        EV_CALL(f,0x430c22,FC_ENTRY(fc_guest_clipcenter),g_eax,g_edx);
        if ((uint8_t)g_eax==2) {
            uint32_t both=ev_byte(g_esi+161)&1;
            if (!both) {
                /* The packed centre is narrowed before the signed dot. */
                g_ecx=(uint32_t)(int16_t)MEM16(f+12)*MEM32(f+60);
                g_edx=(uint32_t)(int16_t)MEM16(f+14)*MEM32(f+64);
                g_eax=(uint32_t)(int16_t)MEM16(f+16)*MEM32(f+68);
                g_ecx+=g_edx+g_eax;
            }
            if (both || (int32_t)g_ecx<=0) video_grid(f);
        }
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    player_add(sp-192,192);
    g_esp=sp+4;
}

/* Select the first pending endpoint. Rejection leaves the transformed
 * direction in the output and does not consume any later candidate. */
void fc_guest_selectendpoint(void) {
    uint32_t sp=g_esp,f=sp-24;
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    g_edi=MEM32(sp+4);
    g_ecx=g_edi+PC_PULSE_FIRST_ENDPOINT_FLAGS;
    g_eax=0;
    while (!(ev_byte(g_ecx)&PC_ENDPOINT_PENDING)) {
        g_ecx+=PC_ENDPOINT_BYTES;
        if (++g_eax==PC_PULSE_ENDPOINT_COUNT) {
            g_eax=0;
            goto done;
        }
    }
    g_esi=MEM32(sp+8);
    /* This register keeps the pulse base plus the slot stride. The
       stores to the output may alias the source. Reload the scale
       between axes and the origin on commit. */
    g_ebx=g_edi+PC_ENDPOINT_BYTES*g_eax;
    uint32_t scale=ev_i16(g_edi+PC_PULSE_RADIUS);
    uint32_t x=ev_word(g_ebx+PC_PULSE_ENDPOINTS+PC_ENDPOINT_DX);
    ev_put(g_esi,fc_asr32(ev_endpoint_product(x,scale),8));
    uint32_t y=ev_word(g_ebx+PC_PULSE_ENDPOINTS+PC_ENDPOINT_DY);
    scale=ev_i16(g_edi+PC_PULSE_RADIUS);
    ev_put(g_esi+4,fc_asr32(ev_endpoint_product(y,scale),8));
    uint32_t z=ev_word(g_ebx+PC_PULSE_ENDPOINTS+PC_ENDPOINT_DZ);
    g_ecx=ev_i16(g_edi+PC_PULSE_RADIUS);
    uint32_t product=ev_endpoint_product(z,g_ecx);
    g_edx=g_edi+PC_PULSE_BASIS;
    g_eax=fc_asr32(product,8);
    player_shift(g_eax,(product>>7)&1);
    ev_put(g_esi+8,g_eax);
    EV_CALL(f,0x44ca65,FC_ENTRY(fc_guest_transform_many),g_edx,g_esi,g_esi,1);
    g_eax=ev_word(g_edi+PC_PULSE_DOME);
    /* A hit callback can change the dome flags between attempts.
       Read them again. If the forward gate is off, test this direction
       against the actor's actual position. A zero dot is accepted. */
    if (!(ev_byte(g_eax+PC_DOME_FLAGS)&FC_DOME_FORWARD)) {
        uint32_t target=MEM32(sp+12);
        uint32_t x0=ev_word(g_edi+PC_PULSE_X);
        uint32_t dx=ev_word(target+PC_ACTOR_X)-x0;
        uint32_t ty=ev_word(target+PC_ACTOR_Y);
        uint32_t tz=ev_word(target+PC_ACTOR_Z);
        MEM32(f+12)=dx;
        g_edx=ty-ev_word(g_edi+PC_PULSE_Y);
        uint32_t z0=ev_word(g_edi+PC_PULSE_Z);
        player_sub(tz,z0);
        g_eax=tz-z0;
        g_ecx=f+12;
        MEM32(f+16)=g_edx;
        MEM32(f+20)=g_eax;
        EV_CALL(f,0x44caa3,FC_ENTRY(fc_guest_dot),g_esi,g_ecx);
        if ((int32_t)g_eax<0) {
            g_eax=fc_frame_low8(g_eax,0);
            goto done;
        }
    }
    x=ev_word(g_edi+PC_PULSE_X);
    x+=ev_word(g_esi);
    y=ev_word(g_esi+4);
    g_edx=ev_word(g_esi+8);
    ev_put(g_esi,x);
    g_eax=ev_word(g_edi+PC_PULSE_Y);
    ev_put(g_esi+4,y+g_eax);
    g_ecx=ev_word(g_edi+PC_PULSE_Z);
    g_edx+=g_ecx;
    ev_put(g_esi+8,g_edx);
    ev_put8(g_ebx+PC_PULSE_FIRST_ENDPOINT_FLAGS,
            ev_byte(g_ebx+PC_PULSE_FIRST_ENDPOINT_FLAGS)&~PC_ENDPOINT_PENDING);
    g_eax=fc_frame_low8(g_eax,1);
done:
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    player_add(sp-12,12);
    g_esp=sp+4;
}

/* Process a confirmed PC input accumulator. A recognized code consumes
 * the input even when its optional action is disabled. */
static inline uint32_t code_player(uint32_t index) {
    return ev_word(PC_PLAYER_ACTORS+4*index);
}

static void code_health(uint32_t f,int raise_limit) {
    if (raise_limit) {
        g_ecx=code_player(g_esi);
        ev_put16(g_ecx+30,32767);
    }
    g_eax=code_player(g_esi);
    uint32_t limit=ev_half(g_eax+30);
    g_edi=ev_i16(g_eax+28);
    ev_put16(g_eax+28,limit);
    g_eax=code_player(g_esi);
    g_ecx=ev_i16(g_eax+30);
    g_edx=ev_i16(g_eax+28);
    g_eax=ev_word(g_eax+172);
    player_add(g_eax,84);
    g_eax+=84;
    EV_CALL(f,0x44ef1d,FC_ENTRY(fc_guest_meterset),g_eax,g_edx,g_ecx);
    g_eax=code_player(g_esi);
    g_ecx=fc_frame_low8(g_ecx,ev_byte(g_eax+32));
    if ((uint8_t)g_ecx) {
        uint32_t flags=ev_word(g_eax+36);
        if (!(flags&0x40000)) {
            player_flags(FK_TEST,flags,0x40000,0);
            EV_CALL(f,0x44ef3e,FC_ENTRY(fc_guest_healthrefresh),g_eax,g_edi);
        }
    }
}

void fc_guest_applycode(void) {
    uint32_t sp=g_esp,f=sp-12;
    g_eax=MEM32(sp+4);
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    EV_CALL(f,0x44ec98,FC_ENTRY(fc_guest_codemix),g_eax);
    uint32_t token=g_eax;
    g_esi=MEM32(sp+8);
    g_ecx=1;
    g_ebx=fc_frame_low8(g_ebx,1);
    unsigned known=1;
    player_sub(token,token);
    switch (token) {
    case 0x32d496d:
        g_eax=MEM32(sp+8);
        g_ecx=code_player(g_eax);
        EV_CALL(f,0x44ee7f,FC_ENTRY(fc_guest_supplycount),g_ecx,FC_WEAPON_GUN);
        break;
    case 0x4f464f:
        g_ecx=MEM32(sp+8);
        g_edx=code_player(g_ecx);
        EV_CALL(f,0x44ecde,FC_ENTRY(fc_guest_supplycount),g_edx,FC_WEAPON_HEAVY);
        break;
    case 0x63a563:
        g_edx=MEM32(sp+8);
        g_eax=code_player(g_edx);
        EV_CALL(f,0x44ed38,FC_ENTRY(fc_guest_supplycount),g_eax,FC_WEAPON_SPECIAL);
        break;
    case 0x1bd6efd:
        g_edx=MEM32(sp+8);
        g_eax=code_player(g_edx);
        EV_CALL(f,0x44ee39,FC_ENTRY(fc_guest_supplyrefill),g_eax,FC_WEAPON_GUN,UINT32_MAX,0);
        break;
    case 0x3449b84:
        g_ecx=MEM32(sp+8);
        g_edx=code_player(g_ecx);
        EV_CALL(f,0x44ef62,FC_ENTRY(fc_guest_supplyrefill),g_edx,FC_WEAPON_HEAVY,UINT32_MAX,0);
        break;
    case 0x58e758:
        g_eax=MEM32(sp+8);
        g_ecx=code_player(g_eax);
        EV_CALL(f,0x44ed17,FC_ENTRY(fc_guest_supplyrefill),g_ecx,FC_WEAPON_SPECIAL,UINT32_MAX,0);
        break;
    case 0xf8f778: {
        uint32_t actor=code_player(MEM32(sp+8));
        uint32_t state=ev_word(actor+PC_ACTOR_PLAYER);
        g_edx=ev_word(PC_SESSION);
        uint32_t score=g_edx+PC_SESSION_POINTS+4*ev_i8(state+PC_PLAYER_INDEX);
        g_ecx=ev_word(score)+200;
        ev_put(score,g_ecx);
        break;
    }
    case 0x16499a4:
        if (ev_word(PC_PLAYER_COUNT)==1) {
            uint32_t player=code_player(0);
            if (player) {
                g_edx=fc_frame_low8(g_edx,ev_byte(player+146));
                g_ecx=(uint8_t)(128-g_edx);
                ev_put8(player+146,g_ecx);
            }
        }
        break;
    case 0x1adcfed: {
        uint32_t session=ev_word(PC_SESSION);
        if (ev_word(session+PC_SESSION_MODE)==FC_SESSION_ASSAULT) {
            ev_put(PC_MISSION_COUNTDOWN,120);
            g_edx=ev_word(session+PC_SESSION_RESULT_B)-MEM32(sp+8)+1;
            ev_put(session+PC_SESSION_RESULT_A,g_edx);
        } else {
            ev_put(PC_PHASE,FC_PHASE_RESULT);
            g_ecx=ev_word(session+PC_SESSION_RESULT_B);
            ev_put(session+PC_SESSION_RESULT_A,g_ecx);
        }
        break;
    }
    case 0x31f78df:
        g_edx=MEM32(sp+8);
        ev_put8(PC_PLAYER_OVERRIDE+g_edx,1);
        break;
    case 0xfedae5da: {
        g_edx=MEM32(sp+8);
        uint32_t state=ev_word(code_player(g_edx)+172);
        g_edx=fc_frame_low8(g_edx,ev_byte(state+223)|1);
        ev_put8(state+223,g_edx);
        break;
    }
    case 0x11081:
    case 0xa9cf51c:
        code_health(f,token==0xa9cf51c);
        break;
    default:
        known=0;
        break;
    }
    fc_frame_test8(known,known);
    g_eax=!known;
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_esp=sp+4;
}

/* A single stdcall argument surrounds a cdecl publisher. */
void fc_guest_publishvalue(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    EV_CALL(sp,0x456f15,FC_ENTRY(fc_guest_displaybind),g_eax);
    g_esp=sp+8;
}

/* Each visual link starts from the original impact target. The two
 * endpoint selectors are independent. High bytes in the narrow color
 * arguments come from the second endpoint's scratch registers. */
static void chain_custom(uint32_t f) {
    g_ecx=fc_frame_low16(g_ecx,ev_half(g_esi+72));
    EV_CALL(f,0x459ccb,FC_ENTRY(fc_guest_endpointactor),g_ebx,0,UINT32_MAX,0,g_ecx,0);
    g_ebp=g_eax;
    uint32_t flags=ev_byte(g_esi+74);
    fc_frame_test8(flags,8);
    if (flags&8) player_test(g_eax=0);
    else g_eax=ev_i16(g_esi+72);
    EV_CALL(f,0x459cee,FC_ENTRY(fc_guest_endpointactor),g_edi,0,UINT32_MAX,0,g_eax,0);
    uint32_t w3=fc_frame_low16(g_edx,ev_half(g_esi+68));
    uint32_t w2=fc_frame_low16(g_ecx,ev_half(g_esi+66));
    uint32_t w1=fc_frame_low16(w3,ev_half(g_esi+64));
    uint32_t w0=fc_frame_low16(w2,ev_half(g_esi+62));
    uint32_t b2=fc_frame_low8(w1,ev_byte(g_esi+61));
    uint32_t b1=fc_frame_low8(w0,ev_byte(g_esi+60));
    uint32_t b0=fc_frame_low8(b2,ev_byte(g_esi+59));
    g_ecx=ev_i16(g_esi+56);
    uint32_t width=ev_i16(g_esi+54);
    g_edx=fc_asr32(width,1);
    player_shift(g_edx,width&1);
    EV_CALL(f,0x459d76,FC_ENTRY(fc_guest_strandbuild),g_ebp,g_eax,g_edx,g_ecx,b0,b1,b2,w0,w1,w2,w3,0,0,1);
}

static void chain_default(uint32_t f) {
    EV_CALL(f,0x459d33,FC_ENTRY(fc_guest_endpointactor),g_ebx,0,UINT32_MAX,0,48,0);
    g_ebp=g_eax;
    EV_CALL(f,0x459d48,FC_ENTRY(fc_guest_endpointactor),g_edi,0,UINT32_MAX,0,48,0);
    EV_CALL(f,0x459d76,FC_ENTRY(fc_guest_strandbuild),g_ebp,g_eax,6,1,127,127,255,1200,32767,0xffffe800u,0,0,0,1);
}

static void chain_damage(uint32_t f) {
    /* There is a padding byte at packet+7. Leave the live caller's
     * stack byte alone. Re-read the strength after emitting each link. */
    g_eax=MEM32(f+44);
    uint32_t strength=MEM32(f+56);
    g_ecx=ev_half(g_eax+20);
    MEM8(f+34)=8;
    MEM32(f+28)=g_ecx;
    g_ecx=ev_half(strength);
    g_edx=f+28;
    MEM16(f+32)=(uint16_t)g_ecx;
    MEM32(f+36)=g_eax;
    EV_CALL(f,0x459dab,NULL,14,g_edi,g_edx,0);
}

static int chain_near(void) {
    uint32_t x=ev_word(g_edi+92);
    uint32_t dx=x-ev_word(g_ebx+92);
    uint32_t y=ev_word(g_edi+96);
    g_edx=y-ev_word(g_ebx+96);
    uint32_t z0=ev_word(g_ebx+100);
    g_ebp=ev_word(g_edi+100)-z0;
    g_ecx=fc_asr32(dx,31);
    if ((int32_t)fc_magnitude32(dx)>=32768) return 0;
    g_edx=fc_magnitude32(g_edx);
    if ((int32_t)g_edx>=32768) return 0;
    g_ebp=fc_magnitude32(g_ebp);
    return (int32_t)g_ebp<32768;
}

static void chain_visit(uint32_t f) {
    uint32_t index=f+16,budget=f+20,visited=f+24;
    g_eax=MEM32(f+44);
    MEM32(budget)=2;
    g_ecx=fc_frame_low8(g_ecx,ev_byte(g_eax+24));
    MEM8(f+48)=(uint8_t)g_ecx;
    player_test(g_ebx);
    ev_invoke(f,0x459bf6,FC_ENTRY(fc_guest_rng_draw_primary),0,NULL);
    g_ecx=ev_word(0x50e420);
    /* Preserve the preview's zero-divisor behavior, including the draw.
     * The unguarded original CPU faults here on an empty selection. */
    uint32_t draw=g_eax;
    g_edx=g_ecx ? draw%g_ecx : 0;
    g_eax=g_ecx ? draw/g_ecx : 0;
    MEM32(visited)=0;
    MEM32(index)=g_edx;
    if ((int32_t)g_ecx<=0) return;
    g_esi=MEM32(f+60);
    do {
        g_edx=MEM32(index);
        g_edi=ev_word(0x50e428+4*g_edx);
        if ((int32_t)ev_word(g_edi+8)<=0 || g_edi==g_ebx) goto advance;
        g_edx=fc_frame_low8(g_edx,ev_byte(g_edi+24));
        if ((uint8_t)g_edx==MEM8(f+48) || (ev_byte(g_edi+36)&1)) goto advance;
        if (chain_near()) {
            g_eax=MEM32(budget)-1;
            MEM32(budget)=g_eax;
            if ((int32_t)g_eax<0) return;
            player_test(g_esi);
            if (g_esi) chain_custom(f);
            else chain_default(f);
            chain_damage(f);
        }
        /* Candidate and callback code may modify the selected array. */
        g_ecx=ev_word(0x50e420);
advance:
        g_eax=MEM32(index)+1;
        MEM32(index)=g_eax;
        if ((int32_t)g_eax>=(int32_t)g_ecx) MEM32(index)=0;
        g_eax=MEM32(visited)+1;
        MEM32(visited)=g_eax;
    } while ((int32_t)g_eax<(int32_t)g_ecx);
}

void fc_guest_chainstrike(void) {
    uint32_t sp=g_esp;
    g_esp-=24;
    uint32_t f=ev_save4();
    g_ebx=MEM32(sp+8);
    if (g_ebx) chain_visit(f);
    ev_done4(f);
    player_add(sp-24,24);
    g_esp=sp+4;
}
