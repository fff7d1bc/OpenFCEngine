/* A camera owns its 5x5 terrain table and a prepared nine-word basis.
   Keep the two bases alive across the shared contact pass. */
#include "scene_view.h"
#include "scene_effects.h"
#include "camera.h"
#include "terrain.h"
#include "native_viewsvc.h"
#include "rewrite_view_layout.h"
#include "rendering/effects/sprites.h"
#include "rendering/effects/effect_pass.h"
#include "rendering/opengl/wide.h"
#include "gameplay/actors/rewrite_props.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/player/player_state.h"
#include "platform/records.h"
#include "core/play_session.h"

static void select_actor_camera(uint32_t actor) {
    fc_select_camera(fc_player_camera_id(fc_get_u32(actor+PC_ACTOR_PLAYER)));
}

void fc_prepare_view(unsigned slot,uint32_t actor,uint32_t basis[9]) {
    select_actor_camera(actor);
    uint32_t camera=fc_get_u32(PC_VIEW);
    uint32_t eye=camera+PC_VIEW_EYE,forward=camera+PC_VIEW_FORWARD;
    FcViewRay ray=fc_view_ray(fc_get_u32(eye+4),fc_get_u32(actor+PC_ACTOR_Y),fc_get_u32(forward+4));
    uint32_t distance=fc_fixed_product(ray.distance,ray.reciprocal);
    if (ray.negative) distance=0u-distance;
    uint32_t z=fc_get_u32(eye+8)-fc_fixed_product(fc_get_u32(forward+8),distance);
    uint32_t x=fc_get_u32(eye)-fc_fixed_product(fc_get_u32(forward),distance);
    fc_set_u32(PC_VIEW_CENTERS+8*slot,z);
    fc_set_u32(PC_VIEW_CENTERS+8*slot+4,x);
    z=fc_shift_signed(z,17)-2;
    x=fc_shift_signed(x,17)-2;
    fc_prepare_terrain(z,x,PC_VIEW_FIELDS+PC_VIEW_STRIDE*slot,basis);
    fc_set_u8(PC_VIEW_ORIGINS+2*slot,z);
    fc_set_u8(PC_VIEW_ORIGINS+2*slot+1,x);
}

static void draw_actors(unsigned slot) {
    int32_t count=(int32_t)fc_get_u32(PC_VIEW_COUNTS+4*slot);
    uint32_t list=fc_get_u32(PC_VIEW_LISTS+4*slot);
    for (int32_t i=0;i<count;i++) {
        uint32_t actor=fc_get_u32(list+4u*i);
        fc_actor_dispatch(fc_get_u32(actor+PC_ACTOR_METHOD),fc_actor_message(FC_ACTOR_DRAW_METHOD,actor,0,0));
    }
    /* A draw callback can replace the list. Read both fields again. */
    count=(int32_t)fc_get_u32(PC_VIEW_COUNTS+4*slot);
    list=fc_get_u32(PC_VIEW_LISTS+4*slot);
    for (int32_t i=0;i<count;i++) {
        uint32_t actor=fc_get_u32(list+4u*i);
        if (!(fc_get_u8(actor+36)&32) && (fc_get_u8(actor+114)&16)) fc_cast_model_shadow(actor+40);
    }
}

void fc_draw_view(unsigned slot,uint32_t actor,const uint32_t basis[9]) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_map(0);
#endif
    select_actor_camera(actor);
    uint32_t z=fc_get_u8(PC_VIEW_ORIGINS+2*slot),x=fc_get_u8(PC_VIEW_ORIGINS+2*slot+1);
    uint32_t table=PC_VIEW_FIELDS+PC_VIEW_STRIDE*slot;
    fc_wide_terrain(z,x,table,basis);
    fc_draw_sprites(z,x,table);
    fc_update_props(z,x,table);
    draw_actors(slot);
    fc_draw_effects(slot);
}
