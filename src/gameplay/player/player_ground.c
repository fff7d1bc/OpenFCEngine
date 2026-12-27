/* Walking and hovering share actor contacts, the bounds of the playable
   area and the translation and rotation of moving supports. */
#include "player_ground.h"
#include "native_locomotion.h"
#include "gameplay/physics/model_contact.h"
#include "gameplay/physics/player_contact.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/physics/rewrite_motion_layout.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/combat/damage.h"
#include "gameplay/rewrite_session_layout.h"
#include "math/native_integer.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"

static uint32_t shape_dimension(uint32_t address) {
    return (uint32_t)(int16_t)fc_get_u16(address);
}

static uint32_t player_slot(uint32_t data) {
    return (uint32_t)(int8_t)fc_get_u8(data+PC_PLAYER_INDEX);
}

static int bounds_overlap(uint32_t collider,uint32_t other) {
    uint32_t dx=fc_get_u32(collider+PC_SHAPE_X)-fc_get_u32(other+PC_SHAPE_X);
    uint32_t dz=fc_get_u32(collider+PC_SHAPE_Z)-fc_get_u32(other+PC_SHAPE_Z);
    uint32_t radius=shape_dimension(collider+PC_SHAPE_RADIUS)<<4;
    uint32_t other_radius=shape_dimension(other+PC_SHAPE_RADIUS)<<4;
    if ((int32_t)fc_contact_separation(dx,dz,other_radius,radius)>=0) return 0;
    uint32_t dy=fc_get_u32(collider+PC_SHAPE_Y)-fc_get_u32(other+PC_SHAPE_Y);
    uint32_t height=shape_dimension(collider+PC_SHAPE_HEIGHT)<<4;
    uint32_t other_height=shape_dimension(other+PC_SHAPE_HEIGHT)<<4;
    return (int32_t)(fc_contact_height(dy,height)-other_height)<0;
}

static int touch_actor(uint32_t player,uint32_t collider,uint32_t source,uint32_t other) {
    /* Strength belongs to the initial contact. Damage and identity come
       from the actor after the detailed shape test. A harmless hit can
       still push the player into a different lane. */
    uint32_t flags=fc_get_u32(source+PC_ACTOR_FLAGS);
    if (!bounds_overlap(collider,other)) return 0;
    uint32_t hits=fc_model_overlap(collider,other);
    if (!hits) return 0;
    uint32_t damage=shape_dimension(source+PC_ACTOR_CONTACT_DAMAGE);
    fc_player_hit(player,damage,fc_get_u32(source+PC_ACTOR_ID));
    fc_queue_contact(player,other,hits,flags);
    return 1;
}

uint32_t fc_player_contacts(uint32_t player) {
    uint32_t data=fc_get_u32(player+PC_ACTOR_PLAYER);
    uint32_t ring=pc_contact_ring(player_slot(data));
    if (!fc_get_u8(ring) && fc_get_u32(PC_PLAYER_COUNT)==1) return 0;
    uint32_t collider=data+PC_PLAYER_COLLIDER;
    memmove(fc_game_pointer(collider+PC_SHAPE_BASIS),fc_game_pointer(player+PC_ACTOR_BASIS),48);
    memmove(fc_game_pointer(collider+PC_SHAPE_X),fc_game_pointer(player+PC_ACTOR_BOUND_CENTER),12);

    /* A callback may replace a queued actor. Snapshot the slot count,
       then validate each identity immediately before testing its model. */
    uint32_t contacts=0;
    unsigned count=fc_contact_count(fc_get_u8(ring));
    for (unsigned i=0;i<count;i++) {
        uint32_t entry=pc_contact_entry(ring,i);
        uint32_t source=fc_get_u32(entry+PC_CONTACT_ACTOR);
        if (fc_get_u32(source+PC_ACTOR_ID)!=fc_get_u32(entry+PC_CONTACT_ID)) continue;
        contacts+=touch_actor(player,collider,source,source+PC_ACTOR_MODEL);
    }
    if (fc_get_u32(PC_PLAYER_COUNT)==2) {
        uint32_t other=fc_get_u32(PC_PLAYER_ACTORS+4*(1u-player_slot(data)));
        if (!(fc_get_u8(other+PC_ACTOR_FLAGS)&4)) {
            uint32_t peer=fc_get_u32(other+PC_ACTOR_PLAYER);
            contacts+=touch_actor(player,collider,other,peer+PC_PLAYER_COLLIDER);
        }
    }
    return contacts;
}

void fc_player_stance(uint32_t actor,int using_item) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t box=fc_get_u32(player+PC_PLAYER_BOX)+PC_BOX_FIRST;
    uint32_t center=using_item?204:294;
    fc_set_u16(box+PC_BOX_CENTER+2,center+25);
    fc_set_u16(box+PC_BOX_EXTENT+2,center-25);
}

static void clamp_axis(uint32_t coordinate,uint32_t limits) {
    uint32_t value=fc_get_u32(coordinate);
    for (unsigned upper=0;upper<2;upper++) {
        uint32_t edge=fc_map_inset(fc_get_u32(limits+4*upper),upper);
        if (fc_outside_cell(value,edge,upper)) {
            fc_set_u32(coordinate,edge);
            return;
        }
    }
}
void fc_clamp_to_map(uint32_t position) {
    clamp_axis(position+8,PC_TERRAIN_LOW_Z);
    clamp_axis(position,PC_TERRAIN_LOW_X);
}

/* Both terms use full fixed-point products. The model transform's
   coarser cross product gives different results on shallow slopes. */
static void cross_velocity(const volatile uint32_t a[3],const volatile uint32_t b[3],
                           volatile uint32_t out[3]) {
    for (unsigned i=0;i<3;i++) {
        unsigned j=(i+1)%3,k=(i+2)%3;
        FcCrossProducts products=fc_cross_products(a[j],b[k],a[k],b[j]);
        out[i]=products.first-products.second;
    }
}
void fc_project_hover_velocity(const volatile uint32_t normal[3],volatile uint32_t velocity[3]) {
    uint32_t side[3];
    cross_velocity(normal,velocity,side);
    cross_velocity(side,normal,velocity);
}

static void translate_rider(uint32_t rider,uint32_t platform,uint32_t history) {
    uint32_t x=fc_get_u32(rider+PC_ACTOR_X),z=fc_get_u32(rider+PC_ACTOR_Z);
    uint32_t last=fc_get_u32(history+PC_LAST_SUPPORT_X);
    fc_set_u32(rider+PC_ACTOR_X,fc_carry_axis(x,last,fc_get_u32(platform+PC_ACTOR_X)).position);
    last=fc_get_u32(history+PC_LAST_SUPPORT_Z);
    fc_set_u32(rider+PC_ACTOR_Z,fc_carry_axis(z,last,fc_get_u32(platform+PC_ACTOR_Z)).position);
}

static uint32_t support_yaw(uint32_t platform) {
    return fc_actor_dispatch(fc_get_u32(platform+PC_ACTOR_METHOD),fc_actor_message(15,platform,0,0));
}

static void rotate_rider(uint32_t rider,uint32_t history,uint32_t yaw) {
    uint32_t turn=fc_carry_turn((int16_t)fc_get_u16(history+PC_LAST_SUPPORT_YAW),yaw);
    if (!turn) return;
    FcRiderHeading heading=fc_carry_heading(fc_get_u16(rider+PC_ACTOR_HEADING),turn);
    fc_set_u16(rider+PC_ACTOR_HEADING,heading.heading);
    uint32_t sine,cosine;
    fc_sincos(heading.heading,pc_quarter_wave(),&sine,&cosine);
    fc_set_u32(rider+PC_MOTION_FACING_X,sine);
    fc_set_u32(rider+PC_MOTION_FACING_Z,cosine);
    uint32_t dx=fc_get_u32(history+PC_LAST_RIDER_X)-fc_get_u32(history+PC_LAST_SUPPORT_X);
    uint32_t dz=fc_get_u32(history+PC_LAST_RIDER_Z)-fc_get_u32(history+PC_LAST_SUPPORT_Z);
    fc_sincos(0u-turn,pc_quarter_wave(),&sine,&cosine);
    uint32_t rx=fc_fixed_product(dx,cosine)-fc_fixed_product(dz,sine);
    uint32_t rz=fc_fixed_product(dx,sine)+fc_fixed_product(dz,cosine);
    uint32_t x=fc_get_u32(rider+PC_ACTOR_X),z=fc_get_u32(rider+PC_ACTOR_Z);
    fc_set_u32(rider+PC_ACTOR_X,fc_carry_axis(x,dx,rx).position);
    fc_set_u32(rider+PC_ACTOR_Z,fc_carry_axis(z,dz,rz).position);
}

void fc_carry_player(uint32_t rider,uint32_t platform) {
    uint32_t history=fc_get_u32(rider+PC_ACTOR_PLAYER)+PC_PLAYER_SUPPORT_HISTORY;
    uint32_t yaw=FC_SUPPORT_UNSAMPLED;
    if (platform && fc_get_u32(rider+PC_ACTOR_SUPPORT)==platform) {
        translate_rider(rider,platform,history);
        yaw=support_yaw(platform);
        rotate_rider(rider,history,yaw);
    }
    fc_set_u32(rider+PC_ACTOR_SUPPORT,platform);
    if (!platform) return;
    fc_set_u32(history+PC_LAST_SUPPORT_X,fc_get_u32(platform+PC_ACTOR_X));
    fc_set_u32(history+PC_LAST_SUPPORT_Z,fc_get_u32(platform+PC_ACTOR_Z));
    /* A returning platform can itself produce the unsampled sentinel.
       In that case the historical second query is observable. */
    if (yaw==FC_SUPPORT_UNSAMPLED) yaw=support_yaw(platform);
    fc_set_u16(history+PC_LAST_SUPPORT_YAW,yaw);
    fc_set_u32(history+PC_LAST_RIDER_X,fc_get_u32(rider+PC_ACTOR_X));
    fc_set_u32(history+PC_LAST_RIDER_Z,fc_get_u32(rider+PC_ACTOR_Z));
}
