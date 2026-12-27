/* Floor tags can carry a player, change traction, request a form or
   deal damage. Landing speed is evaluated separately from the tag. */
#include "player_surface.h"
#include "native_mover.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/player/native_locomotion.h"
#include "gameplay/rewrite_session_layout.h"
#include "math/native_math.h"
#include "math/native_vector.h"
#include "platform/records.h"

enum { SURFACE_DAMAGE=0x48c290, SURFACE_TAGS_PER_FORM=10 };

void fc_turn_from_contact(uint32_t actor) {
    unsigned code=fc_get_u8(actor+PC_MOTION_TURN_QUEUED)&7;
    int16_t heading=(int16_t)fc_get_u16(actor+PC_ACTOR_HEADING);
    uint32_t target=fc_surface_target(heading,code);
    fc_set_u16(actor+PC_ACTOR_HEADING,heading+fc_surface_turn(target,heading));
}

static uint32_t impact_policy(uint32_t slot) {
    uint32_t session=fc_get_u32(PC_SESSION);
    return fc_get_u32(session+(slot?PC_SESSION_OPTION_TWO:PC_SESSION_OPTION_ONE));
}

uint32_t fc_landing_damage(uint32_t actor,uint32_t speed) {
    if ((int32_t)speed<=0x93333) return 0;
    uint32_t scale=fc_impact_scale(speed).scaled;
    uint32_t fraction;
    if (scale<=0x8000) fraction=fc_fixed_product(0x9cc4,scale);
    else if (scale<=0xc000) {
        uint32_t curved=fc_fixed_product(scale,fc_root_q16(scale));
        fraction=fc_fixed_product(0xddb3,curved);
    } else fraction=fc_fixed_product(scale,scale);

    uint32_t health=(int16_t)fc_get_u16(actor+PC_ACTOR_MAX_HEALTH);
    uint32_t units=100*fc_fixed_product(health,fraction);
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    unsigned policy=impact_policy(fc_get_u8(player+PC_PLAYER_INDEX));
    if (policy<3) {
        FcImpactQuotient damage=fc_impact_quotient(units,policy);
        return damage.base+damage.correction;
    }
    return policy==3?0:units;
}

static int protected_slot(unsigned slot) {
    return fc_get_u8(PC_PLAYER_OVERRIDE+(uint32_t)(int8_t)slot)!=0;
}

/* A blocked form change may queue hover for the next update. */
static void request_hover(uint32_t actor) {
    fc_set_u8(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_FORM_BLOCKED,1);
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    unsigned slot=fc_get_u8(player+PC_PLAYER_INDEX);
    if (fc_get_u8(player+PC_PLAYER_FORM)) return;
    if (!impact_policy(slot) && !protected_slot(slot)) {
        fc_set_u8(player+PC_PLAYER_LOSS_MARKER,1);
        player=fc_get_u32(actor+PC_ACTOR_PLAYER);
        fc_set_u16(player+PC_PLAYER_PROTECTION,0);
    } else {
        fc_set_u8(player+PC_PLAYER_REQUESTED_FORM,1);
    }
}

static uint16_t contact_damage(uint32_t actor,unsigned material) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    unsigned slot=fc_get_u8(player+PC_PLAYER_INDEX);
    if (protected_slot(slot)) return 0;
    if (material==2) return 10000;
    if ((material==14 && slot) || (material==15 && slot!=1)) return 0;
    uint32_t form=(int8_t)fc_get_u8(player+PC_PLAYER_FORM);
    uint32_t entry=SURFACE_DAMAGE+SURFACE_TAGS_PER_FORM*form+(material-6);
    return (uint16_t)fc_surface_amount((int8_t)fc_get_u8(entry));
}

void fc_step_on_surface(uint32_t actor,uint32_t material) {
    if (fc_get_u8(actor+PC_MOTION_FLAGS)&FC_WALK_AIRBORNE) return;
    uint8_t traction=0;
    if (material-32<16) {
        FcDisplacement step=fc_surface_displacement(material-32);
        uint32_t coordinate=actor+(step.axis?PC_ACTOR_Z:PC_ACTOR_X);
        fc_set_u32(coordinate,fc_get_u32(coordinate)+(uint32_t)step.delta);
    } else if (material==1) {
        request_hover(actor);
    } else if (material>=3 && material<=5) {
        static const uint8_t factors[]={2,1,3};
        traction=factors[material-3];
    } else if (material==2 || (material>=6 && material<16)) {
        uint16_t damage=contact_damage(actor,material);
        if (damage) {
            FcActorImpact impact={.id=material-100,.amount=damage,.kind=1};
            fc_player_mech_method(fc_impact_message(actor,&impact,0));
        }
    }
    /* A hit can replace the player record. Apply the response to the
       live record even when the previous one took the damage. */
    fc_set_u8(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_SURFACE_FACTOR,traction);
}
