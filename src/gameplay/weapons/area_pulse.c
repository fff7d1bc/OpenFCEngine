/* A pulse borrows its owner's pose. Its twelve moving endpoints can
   deliver additional impacts to the first eligible actor in the roster. */
#include "area_pulse.h"
#include "loadout.h"
#include "rewrite_area_layout.h"
#include "rewrite_pulse_layout.h"
#include "rewrite_weapon_layout.h"
#include "audio/game_audio.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/actor_identity.h"
#include "math/native_geometry.h"
#include "math/native_rng.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/effects/native_generation.h"
#include "rendering/effects/rewrite_dome_layout.h"
#include "rendering/effects/strand.h"
#include "rendering/models/model_draw.h"

static uint32_t signed_half(uint32_t key) {
    return (uint32_t)(int16_t)fc_get_u16(key);
}

static void impact(uint32_t target,uint32_t owner,uint16_t amount) {
    FcActorImpact hit={.id=fc_get_u16(owner+PC_ACTOR_NUMBER),.source=owner,
                       .amount=amount,.kind=8};
    fc_actor_dispatch(fc_get_u32(target+PC_ACTOR_METHOD),fc_impact_message(target,&hit,0));
}

enum { AREA_RECIPIENT=0x4a2c68, AREA_OWNER=0x4a2c6c,
       AREA_END=0x4a2c78, AREA_ORIGIN=0x4a2c84 };

static uint32_t checked_actor(uint32_t slot) {
    uint32_t actor=fc_get_u32(slot);
    if (fc_actor_link(actor,slot+8)==FC_ACTOR_LINK_STALE) {
        fc_set_u32(slot,0);
        return 0;
    }
    return actor;
}

static void delayed_impact(uint32_t elapsed) {
    uint16_t remaining=fc_get_u16(PC_AREA_LAST);
    if ((int16_t)remaining<0) return;
    uint32_t target=checked_actor(AREA_RECIPIENT);
    uint32_t owner=checked_actor(AREA_OWNER);
    remaining-=elapsed;
    fc_set_u16(PC_AREA_LAST,remaining);
    if ((int16_t)remaining>=0 || !target || !owner) return;
    uint32_t head=fc_fixed_endpoint(fc_game_pointer(AREA_ORIGIN),0,256,0);
    uint32_t tail=fc_fixed_endpoint(fc_game_pointer(AREA_END),0,256,0);
    fc_build_strand(head,tail,(FcStrandStyle){4,1,255,96,0,2048,0,0,0,0,0,1});
    target=fc_get_u32(AREA_RECIPIENT);
    uint32_t distance=fc_separation(fc_game_pointer(AREA_END),
                                    fc_game_pointer(target+PC_ACTOR_BOUND_CENTER));
    uint32_t radius=signed_half(target+PC_AREA_ACTOR_RADIUS)+signed_half(PC_AREA_LAST+4);
    if ((int32_t)distance<(int32_t)(radius<<4))
        impact(target,fc_get_u32(AREA_OWNER),fc_get_u16(PC_AREA_LAST+2));
}

static void local_direction(uint32_t pulse,uint32_t endpoint,uint32_t out[3]) {
    uint32_t radius=signed_half(pulse+PC_PULSE_RADIUS);
    for (unsigned i=0;i<3;i++)
        out[i]=fc_effect_axis(fc_get_u32(endpoint+4*i),radius).value;
    fc_transform_points(fc_game_pointer(pulse+PC_PULSE_BASIS),out,out,1);
}

static uint32_t strand_end(uint32_t pulse,uint32_t endpoint) {
    uint32_t point[3];
    local_direction(pulse,endpoint,point);
    for (unsigned i=0;i<3;i++) point[i]+=fc_get_u32(pulse+PC_PULSE_X+4*i);
    return fc_fixed_endpoint(point,0,16,0);
}

static void reflect(uint32_t cell,uint32_t limit) {
    uint16_t angle=fc_get_u16(cell);
    uint32_t diff=limit-angle;
    if ((int16_t)diff<0) fc_set_u16(cell,limit+diff);
    else if ((int16_t)(limit+angle)<0) fc_set_u16(cell,0u-limit-limit-angle);
}

static unsigned dome_flags(uint32_t pulse) {
    return fc_get_u8(fc_get_u32(pulse+PC_PULSE_DOME)+PC_DOME_FLAGS);
}

static void turn_endpoint(uint32_t pulse,uint32_t endpoint) {
    uint32_t now=fc_get_u32(PC_MISSION_CLOCK);
    if ((int32_t)now<=(int32_t)fc_get_u32(endpoint+PC_ENDPOINT_DEADLINE)) return;
    unsigned write=fc_get_u8(endpoint+PC_ENDPOINT_TURN);
    unsigned read=write^1;
    uint32_t wait=63+(fc_random_primary()&127);
    fc_set_u32(endpoint+PC_ENDPOINT_DEADLINE,fc_get_u32(PC_MISSION_CLOCK)+wait);
    uint32_t head=strand_end(pulse,endpoint);
    uint32_t yaw=endpoint+PC_ENDPOINT_ANGLE_Y,pitch=endpoint+PC_ENDPOINT_ANGLE_X;
    uint32_t dy=fc_asr32(fc_random_primary(),22);
    fc_set_u16(yaw+2*write,fc_get_u16(yaw+2*read)+dy);
    uint32_t dx=fc_asr32(fc_random_primary(),22);
    fc_set_u16(pitch+2*write,fc_get_u16(pitch+2*read)+dx);
    if (dome_flags(pulse)&FC_DOME_FORWARD) reflect(yaw+2*write,0x400);
    if (dome_flags(pulse)&FC_DOME_HALF_COLUMN_STEPS) reflect(pitch+2*write,0x200);
    uint32_t axes[9];
    fc_rotate_axes(axes,FC_WORLD_ROTATION,signed_half(yaw+2*write),
                   signed_half(pitch+2*write),0,pc_quarter_wave());
    memcpy(fc_game_pointer(endpoint+PC_ENDPOINT_DX),axes+6,3*sizeof(uint32_t));
    uint32_t tail=strand_end(pulse,endpoint);
    fc_build_strand(head,tail,(FcStrandStyle){8,1,48,48,64,512,0x3000,0,0,0,0,1});
    fc_set_u8(endpoint+PC_ENDPOINT_TURN,read);
    /* A miss leaves a previous request pending. The roster scan owns
       selection and cleanup after all twelve turns. */
    if ((fc_random_primary()&7)==7)
        fc_set_u8(endpoint+PC_ENDPOINT_FLAGS,fc_get_u8(endpoint+PC_ENDPOINT_FLAGS)|PC_ENDPOINT_PENDING);
}

static void advance_pulse(uint32_t pulse,uint32_t owner,uint32_t radius,uint32_t elapsed) {
    uint32_t goal=signed_half(pulse+PC_PULSE_GOAL);
    uint32_t velocity=fc_area_velocity(radius,goal,fc_get_u16(pulse+PC_PULSE_VELOCITY),elapsed);
    fc_set_u16(pulse+PC_PULSE_VELOCITY,velocity);
    fc_set_u16(pulse+PC_PULSE_RADIUS,radius+velocity);
    memcpy(fc_game_pointer(pulse+PC_PULSE_BASIS),fc_game_pointer(owner+PC_ACTOR_BASIS),48);
    if (fc_get_u8(owner+PC_ACTOR_CLASS)==FC_CLASS_PLAYER)
        fc_set_u32(pulse+PC_PULSE_Y,fc_get_u32(pulse+PC_PULSE_Y)+4096);
    else fc_model_socket(owner+PC_ACTOR_MODEL,0,fc_game_pointer(pulse+PC_PULSE_X));
    for (unsigned i=0;i<PC_PULSE_ENDPOINT_COUNT;++i)
        turn_endpoint(pulse,pulse+PC_PULSE_ENDPOINTS+i*PC_ENDPOINT_BYTES);
}

static void deactivate(uint32_t pulse) {
    fc_set_u16(pulse+PC_PULSE_FLAGS,fc_get_u16(pulse+PC_PULSE_FLAGS)&~PC_PULSE_ACTIVE);
}

static uint32_t ammo_field(uint32_t owner,uint32_t pulse,enum FcAmmoBank bank) {
    return pc_ammo(fc_get_u32(owner+PC_ACTOR_PLAYER),fc_get_u32(pulse+PC_PULSE_WEAPON_SLOT),bank);
}

static void consume_ammo(uint32_t pulse) {
    uint32_t owner=fc_get_u32(pulse+PC_PULSE_OWNER);
    int32_t now=(int32_t)fc_get_u32(PC_MISSION_CLOCK);
    if (now<=(int32_t)fc_get_u32(pulse+PC_PULSE_DEADLINE)) return;
    if (fc_get_u8(owner+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER) {
        deactivate(pulse);
        return;
    }
    if (now<=(int32_t)fc_get_u32(pulse+PC_PULSE_NEXT_DRAIN)) return;
    int amount=(int16_t)fc_get_u16(ammo_field(owner,pulse,FC_AMMO_BOOST));
    enum FcAmmoBank bank=amount>0?FC_AMMO_BOOST:FC_AMMO_PRIMARY;
    /* The cue uses the gun's boost, even when a different slot drains. */
    uint32_t player=fc_get_u32(owner+PC_ACTOR_PLAYER);
    int boosted=(int16_t)fc_get_u16(pc_ammo(player,0,FC_AMMO_BOOST))>0;
    fc_repeat_sound(owner,50+boosted);
    if (bank==FC_AMMO_PRIMARY) amount=(int16_t)fc_get_u16(ammo_field(owner,pulse,bank));
    if (amount>0) --amount;
    if (amount<=0) deactivate(pulse);
    fc_set_u16(ammo_field(owner,pulse,bank),amount);
    uint32_t interval=fc_get_u32(pulse+PC_PULSE_INTERVAL);
    fc_set_u32(pulse+PC_PULSE_NEXT_DRAIN,fc_get_u32(PC_MISSION_CLOCK)+interval);
}

static FcVector difference(uint32_t a,uint32_t b) {
    return (FcVector){fc_get_u32(a)-fc_get_u32(b),fc_get_u32(a+4)-fc_get_u32(b+4),
                      fc_get_u32(a+8)-fc_get_u32(b+8)};
}

enum PulseHit { PULSE_SKIP, PULSE_TEST_LINK, PULSE_DIRECT };
static enum PulseHit candidate(uint32_t pulse,uint32_t actor,uint32_t diameter,uint32_t squared) {
    if ((int32_t)fc_get_u32(actor+PC_ACTOR_ID)<=0) return PULSE_SKIP;
    uint32_t owner=fc_get_u32(pulse+PC_PULSE_OWNER);
    if (fc_get_u8(actor+PC_ACTOR_TEAM)==fc_get_u8(owner+PC_ACTOR_TEAM) ||
        (fc_get_u32(actor+PC_ACTOR_FLAGS)&0x1000084u)) return PULSE_SKIP;
    int32_t box=(int32_t)(signed_half(pulse+PC_PULSE_BOX_LIMIT)<<4);
    FcVector delta=difference(actor+PC_ACTOR_BOUND_CENTER,pulse+PC_PULSE_X);
    if ((int32_t)fc_magnitude32(delta.x)>=box || (int32_t)fc_magnitude32(delta.y)>=box ||
        (int32_t)fc_magnitude32(delta.z)>=box) return PULSE_SKIP;
    if (dome_flags(pulse)&FC_DOME_FORWARD) {
        uint32_t key=pulse+PC_PULSE_FORWARD;
        FcVector forward={fc_get_u32(key),fc_get_u32(key+4),fc_get_u32(key+8)};
        if ((int32_t)fc_dot(delta,forward).sum<0) return PULSE_SKIP;
    }
    uint32_t extent=signed_half(actor+PC_AREA_ACTOR_RADIUS);
    FcPulseRange range=fc_pulse_range(delta.x,delta.y,delta.z,extent,diameter,squared);
    if (!fc_area_contact(range.distance_squared,range.reach_squared)) return PULSE_TEST_LINK;
    int links=fc_get_u8(pulse+PC_PULSE_FLAGS)&PC_PULSE_LINKS;
    fc_set_u8(pulse+PC_PULSE_FLASH_DRAWS,PC_PULSE_LINKS);
    fc_set_u16(pulse+PC_PULSE_VELOCITY,links?0xffb0:0xfff0);
    return PULSE_DIRECT;
}

/* Rejection of the first pending endpoint leaves it pending and prevents
   all later endpoints from being considered on the same tick. */
static int link_endpoint(uint32_t pulse,uint32_t actor) {
    if (!(fc_get_u8(pulse+PC_PULSE_FLAGS)&PC_PULSE_LINKS)) return 0;
    uint32_t endpoint=pulse+PC_PULSE_ENDPOINTS;
    unsigned i=0;
    while (!(fc_get_u8(endpoint+PC_ENDPOINT_FLAGS)&PC_ENDPOINT_PENDING)) {
        if (++i==PC_PULSE_ENDPOINT_COUNT) return 0;
        endpoint+=PC_ENDPOINT_BYTES;
    }
    uint32_t point[3];
    local_direction(pulse,endpoint,point);
    if (!(dome_flags(pulse)&FC_DOME_FORWARD)) {
        FcVector direction={point[0],point[1],point[2]};
        FcVector delta=difference(actor+PC_ACTOR_X,pulse+PC_PULSE_X);
        if ((int32_t)fc_dot(direction,delta).sum<0) return 0;
    }
    for (i=0;i<3;i++) point[i]+=fc_get_u32(pulse+PC_PULSE_X+4*i);
    fc_set_u8(endpoint+PC_ENDPOINT_FLAGS,fc_get_u8(endpoint+PC_ENDPOINT_FLAGS)&~PC_ENDPOINT_PENDING);
    uint32_t head=fc_fixed_endpoint(point,0,24,0);
    uint32_t tail=fc_actor_endpoint(actor,0,255,0,24,0);
    fc_build_strand(head,tail,(FcStrandStyle){32,1,127,127,255,682,16384,-12288,0,0,0,1});
    return 1;
}

static void pulse_impact(uint32_t pulse,uint32_t actor) {
    uint16_t amount;
    switch (fc_get_u8(actor+PC_ACTOR_CLASS)) {
    case FC_CLASS_SHOT: case FC_CLASS_SPLIT: case FC_CLASS_MINE:
        if (fc_get_u8(pulse+PC_PULSE_FLAGS)&PC_PULSE_LINKS) amount=1000;
        else amount=(fc_random_primary()&7)==7?300:0;
        break;
    default: amount=fc_get_u16(pulse+PC_PULSE_AMOUNT); break;
    }
    impact(actor,fc_get_u32(pulse+PC_PULSE_OWNER),amount);
}

static void scan_roster(uint32_t pulse,uint32_t radius) {
    uint32_t squared=fc_area_dot_term(radius,radius);
    int first=1;
    /* Callbacks can change the roster length and the flags before the next
       attempt. Direct hits precede links. A box candidate outside the
       radius can still claim the single opportunity to link this tick. */
    for (int32_t i=0;i<(int32_t)fc_get_u32(PC_ACTIVE_COUNT);i++) {
        uint32_t actor=fc_get_u32(PC_ACTIVE_SLOTS+4u*i);
        enum PulseHit hit=candidate(pulse,actor,radius*2,squared);
        if (hit==PULSE_SKIP) continue;
        if (hit==PULSE_DIRECT) pulse_impact(pulse,actor);
        if (first) {
            while (link_endpoint(pulse,actor)) pulse_impact(pulse,actor);
            first=0;
        }
    }
    if (first) {
        uint32_t state=pulse+PC_PULSE_FIRST_ENDPOINT_FLAGS;
        for (unsigned i=0;i<PC_PULSE_ENDPOINT_COUNT;++i,state+=PC_ENDPOINT_BYTES)
            fc_set_u8(state,fc_get_u8(state)&~PC_ENDPOINT_PENDING);
    }
}

static int tick_pulse(uint32_t pulse,uint32_t elapsed) {
    uint32_t owner=fc_get_u32(pulse+PC_PULSE_OWNER);
    if (fc_actor_link(owner,pulse+PC_PULSE_OWNER_ID)==FC_ACTOR_LINK_STALE) return 0;
    if (!(fc_get_u8(pulse+PC_PULSE_FLAGS)&PC_PULSE_ACTIVE)) {
        fc_set_u16(pulse+PC_PULSE_RADIUS,0);
        fc_set_u16(pulse+PC_PULSE_VELOCITY,0);
        return 1;
    }
    /* Collision uses the pre-update radius. Endpoints use the new one. */
    uint32_t radius=signed_half(pulse+PC_PULSE_RADIUS);
    advance_pulse(pulse,owner,radius,elapsed);
    consume_ammo(pulse);
    scan_roster(pulse,radius);
    return 1;
}

void fc_tick_area_weapons(uint32_t elapsed) {
    delayed_impact(elapsed);
    fc_sweep_area_weapons();
    for (uint32_t slot=PC_PULSE_SLOTS;slot<PC_PULSE_SLOT_END;slot+=4) {
        uint32_t pulse=fc_get_u32(slot);
        if (pulse && !tick_pulse(pulse,elapsed)) {
            fc_release_pulse(fc_get_u32(slot));
            fc_set_u32(slot,0);
        }
    }
}
