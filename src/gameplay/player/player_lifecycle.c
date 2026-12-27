/* Player creation and recovery share motion, pose and collision setup. */
#include "player_setup.h"
#include "native_form.h"
#include "native_recovery.h"
#include "rewrite_form_layout.h"
#include "vitals.h"
#include "gameplay/actors/actor_factory.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/rewrite_linkstate.h"
#include "gameplay/physics/floor.h"
#include "gameplay/physics/player_contact.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/weapons/ammunition.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "gameplay/combat/native_health.h"
#include "rendering/models/animation.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/native_packed.h"
#include "platform/records.h"
#include "resources/game_pool.h"

static uint32_t player_of(uint32_t actor) { return fc_get_u32(actor+PC_ACTOR_PLAYER); }
static uint32_t proxy_of(uint32_t actor) { return fc_get_u32(actor+PC_ACTOR_PROXY); }
static uint32_t half(uint32_t key) { return (int16_t)fc_get_u16(key); }

/* The compact model inside the player block has a single frame and
   inherits the transform and bounds of the body. */
static void companion(uint32_t actor) {
    uint32_t data=player_of(actor)+680;
    for (unsigned i=0;i<12;i++) fc_set_u32(data+4*i,i==3?0x08010001:0);
    fc_set_u32(data+56,0);
    fc_set_u32(data+48,0);
    fc_set_u32(data+52,data+60);
    fc_set_u32(data+60,1);
    fc_set_u32(data+64,16);
    fc_initialize_model(player_of(actor)+604,data,0);
    uint32_t target=player_of(actor)+608;
    for (unsigned i=0;i<15;i++) fc_set_u32(target+4*i,fc_get_u32(actor+PC_ACTOR_BASIS+4*i));
}

static void reset_motion(uint32_t actor) {
    uint32_t player=player_of(actor);
    fc_set_u8(actor+PC_MOTION_CLIP,0);
    for (unsigned i=0;i<3;i++) fc_set_u32(player+0x150+4*i,0);
    fc_set_u32(player+0x168,0);
    fc_set_u32(player+0x16c,FC_FORM_UNIT);
    fc_set_u32(player+0x170,0);
    fc_set_u8(actor+PC_MOTION_TURN_QUEUED,0);
    fc_set_u8(actor+PC_MOTION_FLAGS,1);
    fc_set_u8(actor+PC_MOTION_MODE,0);
    fc_set_u8(actor+PC_MOTION_DELAY,0);
    fc_set_u16(actor+PC_ACTOR_FORM_MARKER,0);
    fc_set_u16(player+PC_PLAYER_RESPAWN,0);
    fc_set_u16(player+PC_PLAYER_HOVER_IDLE,0);
    fc_set_u16(player+PC_PLAYER_HOVER_TURN,0);
    fc_set_u8(actor+PC_MOTION_IDLE,0);
    companion(actor);

    /* Each clip uses the form visible at its own selection point. */
    uint8_t form=fc_get_u8(player+PC_PLAYER_FORM);
    int hover=form==FC_FORM_HOVER;
    fc_set_u16(actor+PC_ACTOR_FORM_HEIGHT,hover?4096:0);
    fc_set_u32(player+PC_PLAYER_FORM_BLEND,hover?FC_FORM_UNIT:0);
    fc_clip_select(actor+PC_MOTION_ANIMATION,fc_form_idle(form).body,1,0);
    form=fc_get_u8(player+PC_PLAYER_FORM);
    fc_clip_select(proxy_of(actor)+PC_PROXY_ANIMATION,fc_form_idle(form).proxy,1,0);
    uint32_t proxy=proxy_of(actor);
    fc_frame_bounds(proxy+PC_ACTOR_MODEL,half(proxy+PC_PROXY_FRAME));
    fc_frame_bounds(actor+PC_ACTOR_MODEL,half(actor+PC_MOTION_FRAME));
    fc_refresh_player_shape(actor,fc_get_u32(player+PC_PLAYER_FORM_BLEND));

    for (unsigned i=0;i<3;i++) fc_set_u32(player+PC_PLAYER_DISPLACEMENT_X+4*i,0);
    for (unsigned i=0;i<3;i++) fc_set_u32(player+PC_PLAYER_VELOCITY_X+4*i,0);
    fc_set_u8(player+PC_PLAYER_LOSS_MARKER,0);
    fc_set_u8(player+PC_PLAYER_SURFACE_FACTOR,0);
    fc_set_u8(player+PC_PLAYER_FORM_BLOCKED,0);
    fc_set_u16(player+PC_PLAYER_BLINK,0);
    fc_set_u16(player+PC_PLAYER_PROTECTION,0);
    fc_set_u16(player+PC_PLAYER_SHAKE,0);
    fc_set_u16(player+PC_PLAYER_IMPACT,0);
}

static void publish_player(FcActorMessage message,uint32_t player) {
    uint32_t actor=message.actor;
    uint32_t slot=(int8_t)fc_get_u8(fc_actor_definition(message)+39);
    if (slot==UINT32_MAX || fc_get_u32(PC_PLAYER_ACTORS+4*slot)) {
        slot=0;
        while (fc_get_u32(PC_PLAYER_ACTORS+4*slot)) slot++;
    }
    fc_set_u32(PC_PLAYER_ACTORS+4*slot,actor);
    fc_set_u8(player+PC_PLAYER_INDEX,slot);
    fc_set_u8(player+223,0);
    fc_player_spawn(fc_actor_definition(message),actor);
}

static void player_models(FcActorMessage message,uint32_t player) {
    uint32_t actor=message.actor;
    fc_set_u32(actor+PC_ACTOR_SUPPORT,0);
    uint32_t record=fc_actor_references(message);
    for (unsigned i=0;i<4;i++) {
        uint32_t slot=fc_get_u32(record+24+8*i);
        fc_set_u32(actor+224+4*i,slot?fc_get_u32(slot):0);
    }
    fc_set_u16(player+PC_WEAPON_HEAVY_TIMER+2,0);
    fc_set_u16(player+PC_WEAPON_HEAVY_TIMER,0);
    fc_initialize_model(player+PC_SHOT_PLAYER_MODEL,fc_get_u32(actor+228),0);
    fc_initialize_model(player+PC_SHOT_PLAYER_MODEL+PC_SHOT_PLAYER_MODEL_BYTES,fc_get_u32(actor+228),0);
    fc_initialize_model(player+528,fc_get_u32(actor+232),0);
    uint32_t flags=actor+PC_ACTOR_FLAGS;
    fc_set_u32(flags,(fc_get_u32(flags)&0xfeffffae)|0x40800300);
    uint32_t proxy=fc_attach_player_proxy(actor);
    fc_set_u32(actor+PC_ACTOR_PROXY,proxy);
    uint32_t proxy_flags=proxy+PC_ACTOR_FLAGS;
    fc_set_u32(proxy_flags,fc_get_u32(proxy_flags)|16);
    fc_set_u32(flags,fc_get_u32(flags)|8);
    fc_set_u32(proxy_flags,fc_get_u32(proxy_flags)|8);
    fc_set_u8(actor+PC_ACTOR_MOVE_REMAINDER,0);
    fc_set_u32(actor+PC_ACTOR_KILLER,0);
}

static void spawn_location(FcActorMessage message,uint32_t player) {
    uint32_t actor=message.actor;
    int layer=(int8_t)fc_get_u8(fc_actor_definition(message)+38);
    int rank=layer==0?-1:layer==1?-2:layer-2;
    uint32_t height=fc_ranked_floor(fc_game_pointer(actor+PC_ACTOR_X),rank);
    fc_set_u32(actor+PC_ACTOR_Y,height+512);
    for (unsigned i=0;i<3;i++)
        fc_set_u32(player+PC_PLAYER_SPAWN_X+4*i,fc_get_u32(actor+PC_ACTOR_X+4*i));
    uint16_t heading=fc_get_u16(fc_actor_definition(message)+36);
    fc_set_u32(player+768,0);
    fc_set_u16(player+PC_PLAYER_SPAWN_HEADING,heading);
    fc_set_u16(player+766,0);
    fc_set_u8(player+787,0);
    fc_set_u8(player+785,0);
}

void fc_initialize_player(FcActorMessage message) {
    uint32_t actor=message.actor;
    uint32_t player=fc_pool_alloc(PC_PLAYER_BYTES,2);
    fc_set_u32(actor+PC_ACTOR_PLAYER,player);
    memset(fc_game_pointer(player),0,48);
    fc_initialize_actor(message);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    fc_clip_initialize(fc_get_u32(model+16),actor+PC_MOTION_ANIMATION,1,0);
    fc_set_u8(actor+114,(fc_get_u8(actor+114)&0xef)|32);
    fc_set_u32(PC_PLAYER_COUNT,fc_get_u32(PC_PLAYER_COUNT)+1);
    publish_player(message,player);
    player_models(message,player);
    spawn_location(message,player);

    uint32_t session=fc_get_u32(PC_SESSION),base=half(actor+PC_ACTOR_MAX_HEALTH);
    if (fc_get_u32(session+PC_SESSION_PLAYERS)==2 && !fc_get_u32(session+PC_SESSION_MODE))
        base+=fc_coop_health_bonus((int32_t)base);
    uint8_t side=fc_get_u8(player_of(actor)+PC_PLAYER_INDEX);
    FcInitialHealth health=fc_initial_health(base,fc_get_u32(pc_weapon_option(session,side)));
    if (health.protect) fc_set_u8(PC_PLAYER_OVERRIDE+(int8_t)side,1);
    uint32_t limit=(int16_t)health.limit;
    fc_set_u16(actor+PC_ACTOR_HEALTH,limit);
    fc_set_u16(actor+PC_ACTOR_MAX_HEALTH,limit);
    fc_initialize_meter(pc_player_meter(player,0),limit,limit);
    reset_motion(actor);
}

void fc_respawn_player(uint32_t actor) {
    fc_set_u32(actor+PC_ACTOR_ID,fc_get_u32(actor+PC_ACTOR_ID)&~(uint32_t)FC_RECOVERY_HIDDEN);
    uint32_t proxy=proxy_of(actor),player=player_of(actor);
    fc_set_u32(proxy+PC_ACTOR_ID,fc_get_u32(proxy+PC_ACTOR_ID)&~(uint32_t)FC_RECOVERY_HIDDEN);
    fc_set_u8(actor+PC_ACTOR_DAMAGE_KIND,fc_get_u8(actor+PC_ACTOR_DAMAGE_KIND)&15);
    for (unsigned i=0;i<3;i++)
        fc_set_u32(actor+PC_ACTOR_X+4*i,fc_get_u32(player+PC_PLAYER_SPAWN_X+4*i));
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL),frame=half(actor+112);
    uint32_t position=fc_get_u32(model+52)+16*frame+8;
    fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(position),
                   fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
    fc_model_socket(actor+PC_ACTOR_MODEL,0,fc_game_pointer(proxy_of(actor)+PC_ACTOR_X));

    FcRespawnPose pose=fc_respawn_pose((int16_t)fc_get_u16(player+PC_PLAYER_SPAWN_HEADING));
    fc_set_u16(actor+PC_ACTOR_HEADING,pose.heading);
    fc_set_u8(player+PC_PLAYER_REQUESTED_FORM,pose.alternate);
    fc_set_u8(player+PC_PLAYER_FORM,pose.alternate);
    proxy=proxy_of(actor);
    fc_set_u16(actor+0xb4,0);
    fc_set_u16(actor+0xb2,0);
    fc_set_u32(actor+PC_ACTOR_SUPPORT,0);
    fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)&0xfcffffef);
    fc_set_u32(proxy+PC_ACTOR_FLAGS,fc_get_u32(proxy+PC_ACTOR_FLAGS)&0xfcffffff);
    fc_set_u8(player+PC_PLAYER_FORM_DIRECTION,0);

    uint32_t health=half(actor+PC_ACTOR_MAX_HEALTH);
    fc_set_u16(actor+PC_ACTOR_HEALTH,health);
    fc_update_meter(player,0,health);
    for (unsigned slot=0;slot<FC_WEAPON_SLOTS;slot++) fc_refill_slot(actor,slot,-1);
    /* Clear the three boost counts after normal refills without disturbing
       the shared weapon definitions. */
    for (unsigned slot=0;slot<FC_WEAPON_SLOTS;slot++) fc_set_u16(pc_ammo(player,slot,FC_AMMO_BOOST),0);
    reset_motion(actor);
    uint32_t program=fc_get_u32(actor+0x98);
    if (program) fc_run_expression(program,0,UINT32_MAX,actor);
}
