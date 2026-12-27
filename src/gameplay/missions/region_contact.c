/* An encounter may trigger a script, retire the actor and consume the region. */
#include "regions.h"
#include "gameplay/player/player_state.h"
#include "native_region.h"
#include "rewrite_region_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/native_commands.h"
#include "platform/records.h"
#include "core/play_session.h"

static int axis_inside(uint32_t coordinate,uint32_t center,uint32_t bound,uint32_t radius) {
    return fc_region_contact_axis(coordinate,(int16_t)fc_get_u16(center),
                                  (int16_t)fc_get_u16(bound),radius).inside;
}

int fc_region_contact(uint32_t region,uint32_t actor) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_region(region,actor);
#endif
    uint32_t radius=fc_get_u32(actor+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS);
    if (!axis_inside(fc_get_u32(actor+PC_ACTOR_X),region+PC_REGION_X,region+PC_REGION_HALF_X,radius) ||
        !axis_inside(fc_get_u32(actor+PC_ACTOR_Z),region+PC_REGION_Z,region+PC_REGION_HALF_Z,radius) ||
        !axis_inside(fc_get_u32(actor+PC_ACTOR_Y),region+PC_REGION_Y,region+PC_REGION_HALF_Y,radius)) return 0;
    if (fc_get_u8(actor+PC_ACTOR_CLASS)==FC_CLASS_PLAYER &&
        (fc_get_u8(region+PC_REGION_FLAGS)&FC_REGION_CHECK_PLAYER) &&
        !fc_player_pressed(fc_get_u32(actor+PC_ACTOR_PLAYER),PC_PLAYER_USE_LATCH)) return 0;
    uint32_t script=fc_get_u32(region+PC_REGION_SCRIPT);
    if (script) fc_run_expression(script,0,fc_get_u16(actor+PC_ACTOR_NUMBER)&FC_REGION_SCRIPT_MASK,0);
    /* Both the script and retirement can change the live flags. */
    if (fc_get_u8(actor+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER &&
        (fc_get_u8(region+PC_REGION_FLAGS)&FC_REGION_RETIRE_ACTOR)) {
        fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|FC_COMMAND_RETIRING);
        fc_retire_actor(actor);
    }
    return fc_region_after_contact(fc_get_u8(region+PC_REGION_FLAGS)).remove;
}
