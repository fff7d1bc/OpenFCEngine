/* Mission commands from level scripts, split projectiles and player input. */
#include "mission_rules.h"
#include "gameplay/physics/rewrite_motion_layout.h"
#include "native_initsvc.h"
#include "native_region.h"
#include "rewrite_region_layout.h"
#include "native_progression.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_identity.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/ai/native_route_policy.h"
#include "gameplay/ai/rewrite_route_layout.h"
#include "gameplay/combat/damage.h"
#include "gameplay/player/vitals.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"
#include "gameplay/weapons/ammunition.h"
#include "gameplay/weapons/native_weapon.h"
#include "gameplay/weapons/rewrite_field_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "platform/records.h"
#include "math/native_geometry.h"

void fc_set_rule_uses(uint32_t row,uint32_t command,uint32_t uses) {
    if (command!=126) return;
    uint32_t table=fc_get_u32(PC_RULE_TABLE);
    fc_set_u32(pc_rule_field(table,row,FC_USES),uses);
}

void fc_region_message(uint32_t key,uint32_t command,uint32_t value) {
    uint32_t region=fc_get_u32(PC_REGION_HEAD);
    while (region && fc_get_u32(region+PC_REGION_ID)!=key)
        region=fc_get_u32(region+PC_REGION_NEXT);
    if (!region || command!=FC_REGION_COMMAND) return;
    switch (fc_region_command(value)) {
    case FC_REGION_ENABLE: {
        uint8_t flags=fc_get_u8(region+PC_REGION_FLAGS);
        fc_set_u16(region+PC_REGION_DELAY,0);
        fc_set_u8(region+PC_REGION_FLAGS,flags&~FC_REGION_DISABLED);
        break;
    }
    case FC_REGION_DISABLE:
        fc_set_u8(region+PC_REGION_FLAGS,fc_get_u8(region+PC_REGION_FLAGS)|FC_REGION_DISABLED);
        break;
    case FC_REGION_REMOVE:
        fc_set_u8(region+PC_REGION_PENDING,1);
        break;
    }
}

void fc_set_graph_node_flag(uint32_t graph,uint32_t close_node,uint32_t index) {
    if (close_node>1 || (int32_t)graph<0 || (int32_t)graph>=(int32_t)fc_get_u32(PC_GRAPH_COUNT)) return;
    uint32_t record=fc_get_u32(pc_route_graph_slot(graph));
    uint32_t links=pc_route_node(record,index)+PC_NODE_LINKS;
    uint8_t bits=fc_get_u8(links);
    fc_set_u8(links,close_node?bits|FC_NODE_CLOSED:bits&~FC_NODE_CLOSED);
}

uint32_t fc_read_actor_attribute(uint32_t number,uint32_t field) {
    uint32_t actor=fc_find_actor_by_number(number);
    if (!actor) return 0;
    return fc_actor_dispatch(fc_get_u32(actor+PC_ACTOR_METHOD),
                             fc_actor_message(12,actor,field,0));
}

void fc_split_explosion(uint32_t actor,uint32_t extra) {
    uint32_t radius=fc_get_u32(actor+PC_SPLIT_BLAST_RADIUS);
    const uint32_t *position=fc_game_pointer(actor+PC_ACTOR_X);
    if ((int32_t)radius>0) {
        int16_t amount=(int16_t)fc_get_u16(actor+PC_ACTOR_CONTACT_DAMAGE);
        fc_area_damage(position,amount,radius,fc_get_u32(actor+PC_SPLIT_SOURCE));
        return;
    }
    /* The signed distance can wrap below a nonpositive radius. Recheck
       the recipient's current handler after the query in this rare case. */
    uint32_t target=fc_get_u32(actor+PC_SPLIT_TARGET);
    if (fc_actor_link(target,actor+PC_SPLIT_TARGET_ID)!=FC_ACTOR_LINK_MATCH) return;
    uint32_t distance=fc_separation(fc_game_pointer(target+PC_ACTOR_BOUND_CENTER),position);
    if ((int32_t)distance>=(int32_t)radius) return;
    int16_t amount=(int16_t)fc_get_u16(actor+PC_ACTOR_CONTACT_DAMAGE);
    FcRadiusResponse response=fc_radius_response(radius,distance,amount);
    fc_set_u16(actor+PC_ACTOR_CONTACT_DAMAGE,response.product>>16);
    if (fc_actor_dispatch(fc_get_u32(target+PC_ACTOR_METHOD),
                          fc_actor_message(FC_ACTOR_QUERY_METHOD,target,actor,extra)))
        fc_actor_dispatch(fc_get_u32(target+PC_ACTOR_METHOD),
                          fc_actor_message(FC_HIT_CONTACT,target,actor,extra));
}

static uint32_t code_token(uint32_t digits) {
    for (unsigned i=0;i<10;i++) {
        digits<<=1;
        digits^=(digits>>3)&0x800;
        digits^=(digits>>5)&0x40;
        digits^=(digits>>2)&0x8000;
        digits^=(digits>>16)&1;
    }
    return digits;
}

static void restore_health(uint32_t actor,int raise_limit) {
    if (raise_limit) fc_set_u16(actor+PC_ACTOR_MAX_HEALTH,32767);
    int16_t limit=(int16_t)fc_get_u16(actor+PC_ACTOR_MAX_HEALTH);
    int16_t previous=(int16_t)fc_get_u16(actor+PC_ACTOR_HEALTH);
    fc_set_u16(actor+PC_ACTOR_HEALTH,limit);
    fc_initialize_meter(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_METERS,limit,limit);
    if (fc_get_u8(actor+PC_ACTOR_BANDS) && !(fc_get_u32(actor+PC_ACTOR_FLAGS)&0x40000))
        fc_refresh_injury(actor,previous);
}

int fc_apply_code(uint32_t digits,unsigned player) {
    uint32_t actor=fc_get_u32(PC_PLAYER_ACTORS+4*player);
    uint32_t token=code_token(digits);
    switch (token) {
    case 0x32d496d: fc_boost_slot(actor,FC_WEAPON_GUN); break;
    case 0x4f464f: fc_boost_slot(actor,FC_WEAPON_HEAVY); break;
    case 0x63a563: fc_boost_slot(actor,FC_WEAPON_SPECIAL); break;
    case 0x1bd6efd: fc_refill_slot(actor,FC_WEAPON_GUN,-1); break;
    case 0x3449b84: fc_refill_slot(actor,FC_WEAPON_HEAVY,-1); break;
    case 0x58e758: fc_refill_slot(actor,FC_WEAPON_SPECIAL,-1); break;
    case 0xf8f778: {
        uint32_t state=fc_get_u32(actor+PC_ACTOR_PLAYER);
        uint32_t score=fc_get_u32(PC_SESSION)+PC_SESSION_POINTS+4*(int8_t)fc_get_u8(state+PC_PLAYER_INDEX);
        fc_set_u32(score,fc_get_u32(score)+200);
        break;
    }
    case 0x16499a4:
        if (fc_get_u32(PC_PLAYER_COUNT)==1) {
            uint32_t first=fc_get_u32(PC_PLAYER_ACTORS);
            if (first) {
                uint32_t u=first+PC_ACTOR_U_SHIFT;
                fc_set_u8(u,128-fc_get_u8(u));
            }
        }
        break;
    case 0x1adcfed: {
        uint32_t session=fc_get_u32(PC_SESSION);
        if (fc_get_u32(session+PC_SESSION_MODE)==FC_SESSION_ASSAULT) {
            fc_set_u32(PC_MISSION_COUNTDOWN,120);
            fc_set_u32(session+PC_SESSION_RESULT_A,fc_get_u32(session+PC_SESSION_RESULT_B)-player+1);
        } else {
            fc_set_u32(PC_PHASE,FC_PHASE_RESULT);
            fc_set_u32(session+PC_SESSION_RESULT_A,fc_get_u32(session+PC_SESSION_RESULT_B));
        }
        break;
    }
    case 0x31f78df: fc_set_u8(PC_PLAYER_OVERRIDE+player,1); break;
    case 0xfedae5da: {
        uint32_t state=fc_get_u32(actor+PC_ACTOR_PLAYER);
        fc_set_u8(state+PC_PLAYER_JUMP_FLAGS,fc_get_u8(state+PC_PLAYER_JUMP_FLAGS)|1);
        break;
    }
    case 0x11081: case 0xa9cf51c: restore_health(actor,token==0xa9cf51c); break;
    default:return 0;
    }
    return 1;
}
