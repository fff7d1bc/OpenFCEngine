/* A loose pickup grants directly on contact. A supply pad saves the
   recipient on contact and delivers its reward on the next update. */
#include "interactions.h"
#include "actor_dispatch_rules.h"
#include "actor_lifecycle.h"
#include "native_hinge.h"
#include "native_linkstate.h"
#include "native_setupsvc.h"
#include "rewrite_actor_order.h"
#include "rewrite_hinge_frame.h"
#include "rewrite_linkstate.h"
#include "gameplay/ai/rewrite_flight.h"
#include "gameplay/ai/rewrite_travel.h"
#include "gameplay/physics/floor.h"
#include "gameplay/player/player_state.h"
#include "gameplay/player/vitals.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/weapons/ammunition.h"
#include "gameplay/weapons/rewrite_pickup_layout.h"
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/effects/effect_request.h"
#include "rendering/models/animation.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/native_packed.h"
#include "rendering/opengl/wide.h"

static void initialize_pickup(FcActorMessage message) {
    fc_common_actor_method(message);
    uint32_t actor=message.actor;
    uint32_t def=fc_actor_definition(message);
    int16_t largest=fc_get_u16(def+PC_PICKUP_DEF_EXTENTS);
    for (unsigned i=1;i<3;i++) {
        int16_t side=fc_get_u16(def+PC_PICKUP_DEF_EXTENTS+2*i);
        if (side>largest) largest=side;
    }
    if (!fc_get_u32(actor+PC_ACTOR_MODEL)) {
        fc_set_u16(actor+PC_PICKUP_MAX_EXTENT,largest);
        fc_set_u32(actor+PC_PICKUP_WORLD_EXTENT,fc_hinge_world(largest));
    }
    fc_set_u32(actor+PC_PICKUP_FILTER,fc_get_u8(def+PC_PICKUP_DEF_FILTER));
    fc_set_u16(actor+PC_PICKUP_FILTER_VALUE,fc_get_u16(def+PC_PICKUP_DEF_FILTER_VALUE));
    fc_set_u32(actor+PC_PICKUP_PAYLOAD,fc_get_u32(def+PC_PICKUP_DEF_PAYLOAD));
    for (unsigned i=0;i<3;i++)
        fc_set_u32(actor+PC_PICKUP_EXTENT_X+4*i,fc_hinge_world(fc_get_u16(def+PC_PICKUP_DEF_EXTENTS+2*i)));
    FcPickupPeriod period=fc_pickup_period(fc_get_u32(def+PC_PICKUP_DEF_RATE));
    fc_set_u32(actor+PC_PICKUP_PERIOD,period.ticks);
    if (period.clamp) fc_set_u32(actor+PC_PICKUP_PERIOD,1);
    fc_set_u32(actor+PC_PICKUP_ELAPSED,0);
    int32_t rank=fc_surface_rank((int8_t)fc_get_u8(def+PC_PICKUP_DEF_LAYER));
    uint32_t floor=fc_ranked_floor(fc_game_pointer(actor+PC_ACTOR_X),rank);
    fc_set_u32(actor+PC_ACTOR_Y,floor+fc_hinge_world(fc_get_u16(def+PC_PICKUP_DEF_HEIGHT)));
    fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|0x800001);
    int16_t facing=fc_get_u16(def+PC_PICKUP_DEF_HEADING);
    if (facing>=0) {
        fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,facing,0,0,pc_quarter_wave());
        fc_set_u32(actor+PC_PICKUP_ROTATION,0);
    } else {
        int32_t rate=(int16_t)fc_get_u16(def+PC_PICKUP_DEF_ROTATION)*16;
        fc_set_u16(actor+PC_PICKUP_HEADING,0);
        fc_set_u32(actor+PC_PICKUP_ROTATION,fc_shift_signed((uint32_t)(rate/218),4));
    }
    if (fc_get_u32(actor+PC_PICKUP_FILTER)==FC_USE_CLASS &&
        fc_get_u16(actor+PC_PICKUP_FILTER_VALUE)==FC_CLASS_PLAYER)
        fc_set_u32(actor+PC_PICKUP_FILTER,FC_USE_PROXY_AS_PLAYER);
}

static void award_health(uint32_t actor,FcPickupAmount amount) {
    int32_t maximum=(int16_t)fc_get_u16(actor+PC_ACTOR_MAX_HEALTH);
    int32_t current=(int16_t)fc_get_u16(actor+PC_ACTOR_HEALTH);
    int32_t health=amount.full_health?maximum:fc_health_award(current,maximum,amount.health).applied;
    fc_set_u16(actor+PC_ACTOR_HEALTH,health);
    fc_update_meter(fc_get_u32(actor+PC_ACTOR_PLAYER),0,health);
    if (fc_get_u8(actor+PC_ACTOR_BANDS) && !(fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_ACTOR_SKIP_BANDS))
        fc_refresh_injury(actor,current);
}

typedef struct {
    uint32_t actor,payload;
    int32_t ammo;
} PickupSupply;

static uint32_t supply_payload(void *context) {
    return ((PickupSupply *)context)->payload;
}

static void supply_slot(void *context,enum FcAmmoBank bank,unsigned slot,unsigned remaining) {
    const PickupSupply *supply=context;
    (void)remaining;
    if (bank==FC_AMMO_PRIMARY) fc_refill_slot(supply->actor,slot,supply->ammo);
    else fc_boost_slot(supply->actor,slot);
}

/* Health can be shared in a two-player session. Timers, ammunition
   and boosts always belong to the collector. Resolve each live slot
   only after the previous player's callbacks have finished. */
static void award(uint32_t collector,uint32_t payload,FcPickupAmount amount) {
    if (fc_get_u8(collector+PC_ACTOR_CLASS)==FC_CLASS_PLAYER_PROXY) {
        collector=fc_get_u32(collector+PC_PROXY_OWNER);
        if (!collector) return;
    }
    for (unsigned i=0;i<2;i++) {
        uint32_t actor=fc_get_u32(pc_order_player(i));
        if (!actor) continue;
        int32_t players=actor==collector?0:(int32_t)fc_get_u32(PC_PLAYER_COUNT);
        uint32_t mode=0;
        if (fc_pickup_can_share(players))
            mode=fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE);
        enum FcPickupRecipient recipient=fc_pickup_recipient(actor==collector,players,mode);
        if (recipient==FC_PICKUP_NONE) continue;
        if (payload&FC_PICKUP_HEALTH) award_health(actor,amount);
        if (recipient!=FC_PICKUP_PERSONAL) continue;
        FcPickupTimers timers=fc_pickup_timers(payload);
        if (timers.blink) fc_set_u16(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_BLINK,timers.blink);
        if (timers.protection)
            fc_set_u16(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_PROTECTION,timers.protection);
        PickupSupply supply={actor,payload,(int32_t)amount.ammo};
        FcPickupSupplies supplies={&supply,supply_payload,supply_slot};
        fc_pickup_supplies(payload,&supplies);
    }
}

static void collect(uint32_t item,uint32_t player) {
    if (!fc_get_u32(item+PC_ACTOR_ID)) return;
    if (fc_get_u8(player+PC_ACTOR_CLASS)==FC_CLASS_PLAYER_PROXY) player=fc_get_u32(player+PC_PROXY_OWNER);
    if (fc_get_u8(player+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER) return;
    for (unsigned i=0;i<3;i++) {
        uint32_t delta=fc_get_u32(item+PC_ACTOR_X+4*i)-fc_get_u32(player+PC_ACTOR_X+4*i);
        if (!fc_inside_extent(delta,fc_get_u32(item+PC_PICKUP_EXTENT_X+4*i))) return;
    }
    uint32_t payload=fc_get_u32(item+PC_PICKUP_PAYLOAD);
    if (payload&FC_PICKUP_IMMEDIATE) {
        award(player,payload,fc_pickup_amount(1,UINT32_MAX,0));
    } else {
        uint32_t elapsed=fc_get_u32(item+PC_PICKUP_ELAPSED)+fc_get_u32(PC_MISSION_DELTA);
        fc_set_u32(item+PC_PICKUP_ELAPSED,elapsed);
        FcPickupStep step=fc_pickup_step(elapsed,fc_get_u32(item+PC_PICKUP_PERIOD));
        if (step.due) {
            fc_set_u32(item+PC_PICKUP_ELAPSED,step.remaining);
            award(player,payload,fc_pickup_amount(0,0,step.count));
        }
    }
    /* Retirement is checked even when the period has not elapsed. */
    if (fc_get_u32(item+PC_PICKUP_PAYLOAD)&FC_PICKUP_ONCE) fc_retire_actor(item);
}

static int pickup_allows(uint32_t item,uint32_t other) {
    if (fc_get_u8(other+PC_ACTOR_CLASS)==FC_CLASS_CAPTAIN &&
        fc_pickup_notifies_captain((int16_t)fc_get_u16(item+PC_ACTOR_HEALTH))) {
        uint32_t dx=fc_get_u32(item+PC_ACTOR_BOUND_CENTER)-fc_get_u32(other+PC_ACTOR_BOUND_CENTER);
        uint32_t dz=fc_get_u32(item+PC_ACTOR_CENTER_Z)-fc_get_u32(other+PC_ACTOR_CENTER_Z);
        FcApproximation range=fc_distance2(dx,dz);
        if ((int32_t)(range.major+range.correction)<FC_PICKUP_NOTIFY_RANGE) {
            if (fc_get_u32(item+PC_PICKUP_PAYLOAD)&FC_PICKUP_HEALTH) fc_restore_captain_health(other);
            if (fc_get_u32(item+PC_PICKUP_PAYLOAD)&FC_PICKUP_ONCE) fc_retire_actor(item);
        }
        return 0;
    }
    return fc_can_use(fc_get_u8(item+PC_PICKUP_FILTER),fc_get_u16(item+PC_PICKUP_FILTER_VALUE),other,0);
}

static void update_pickup(uint32_t actor,uint16_t elapsed) {
    if (!fc_get_u32(actor+PC_PICKUP_ROTATION)) return;
    uint32_t rate=fc_get_u16(actor+PC_PICKUP_ROTATION);
    uint32_t heading=(fc_get_u16(actor+PC_PICKUP_HEADING)+rate*elapsed)&4095;
    fc_set_u16(actor+PC_PICKUP_HEADING,heading);
    fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,heading,0,0,pc_quarter_wave());
    uint32_t frame=(int16_t)fc_get_u16(actor+PC_ACTOR_FRAME);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t source=pc_contact_boxes(fc_get_u32(model+PC_MODEL_CONTACT_BOXES),frame);
    fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(source),
                   fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
    if ((fc_get_u8(actor+PC_PICKUP_PAYLOAD)&240) && (fc_get_u8(PC_MISSION_CLOCK)&128))
        fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|0x2000000);
}

uint32_t fc_pickup_method(FcActorMessage message) {
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return 216;
    case FC_ACTOR_INIT_METHOD: initialize_pickup(message); return 0;
    case FC_ACTOR_QUERY_METHOD: return pickup_allows(message.actor,message.argument);
    case FC_HIT_CONTACT: collect(message.actor,message.argument); return 0;
    case FC_ACTOR_TICK_METHOD: update_pickup(message.actor,message.argument); return 0;
    default: return fc_common_actor_method(message);
    }
}

/* The item model has its own optional animation. The base always
   initializes its clip and anchors the item at socket zero. */
static void initialize_pad(FcActorMessage message) {
    fc_common_actor_method(message);
    uint32_t actor=message.actor;
    uint32_t def=fc_actor_definition(message);
    fc_set_u16(actor+PC_GRANT_TRIGGER,fc_get_u16(def+PC_GRANT_DEF_TRIGGER));
    fc_set_u8(actor+PC_GRANT_FILTER,fc_get_u8(def+PC_GRANT_DEF_FILTER));
    fc_set_u16(actor+PC_GRANT_VALUE,fc_get_u16(def+PC_GRANT_DEF_VALUE));
    fc_set_u32(actor+PC_GRANT_PAYLOAD,fc_get_u32(def+PC_GRANT_DEF_PAYLOAD)|FC_PICKUP_IMMEDIATE);
    fc_set_u16(actor+PC_GRANT_AMOUNT,fc_get_u16(def+PC_GRANT_DEF_AMOUNT));
    fc_set_u16(actor+PC_GRANT_DELAY,fc_get_u16(def+PC_GRANT_DEF_DELAY));
    fc_set_u8(actor+PC_GRANT_MODE,FC_GRANT_IDLE);
    fc_set_u16(actor+PC_GRANT_TIMER,0);

    int32_t rank=fc_surface_rank((int8_t)fc_get_u8(def+PC_GRANT_DEF_LAYER));
    uint32_t floor=fc_ranked_floor(fc_game_pointer(actor+PC_ACTOR_X),rank);
    fc_set_u32(actor+PC_ACTOR_Y,floor+fc_hinge_world(fc_get_u16(def+PC_GRANT_DEF_HEIGHT)));
    fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|0x800001);
    int16_t yaw=fc_get_u16(def+PC_GRANT_DEF_YAW);
    fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,yaw,0,0,pc_quarter_wave());

    uint32_t frame=(int16_t)fc_get_u16(actor+PC_ACTOR_FRAME);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t boxes=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
    fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(pc_contact_boxes(boxes,frame)),
                   fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
    model=fc_get_u32(actor+PC_ACTOR_MODEL);
    fc_clip_initialize(fc_get_u32(model+PC_MODEL_ANIMATIONS),actor+PC_GRANT_CLIP,1,0);
    uint32_t bundle=fc_actor_references(message);
    uint32_t link=fc_get_u32(bundle+PC_GRANT_ITEM_LINK);
    fc_initialize_model(actor+PC_GRANT_ITEM_MODEL,link?fc_get_u32(link):0,0);
    uint32_t item=fc_get_u32(actor+PC_GRANT_ITEM_MODEL);
    uint32_t clip=fc_get_u32(item+PC_MODEL_ANIMATIONS);
    if (clip) fc_clip_initialize(clip,actor+PC_GRANT_ITEM_CLIP,1,0);
    fc_model_socket(actor+PC_ACTOR_MODEL,0,fc_game_pointer(actor+PC_GRANT_ITEM_POSITION));
    fc_set_u16(actor+PC_GRANT_YAW,0);
}

static uint32_t pad_query(uint32_t actor,uint32_t other) {
    enum FcContactQuery query=fc_pad_query(fc_get_u8(actor+PC_GRANT_MODE));
    int allowed=query!=FC_NO_USE_QUERY &&
        fc_can_use(fc_get_u8(actor+PC_GRANT_FILTER),fc_get_u16(actor+PC_GRANT_VALUE),
                   other,query==FC_QUERY_ACTOR_AND_PLAYERS);
    FcPadResult result=fc_pad_result(allowed);
    if (result.try_grant) fc_touch_grant(actor,other);
    return result.pair_result;
}

static void grant(uint32_t actor) {
    uint32_t amount=(int16_t)fc_get_u16(actor+PC_GRANT_AMOUNT);
    uint32_t payload=fc_get_u32(actor+PC_GRANT_PAYLOAD);
    uint32_t recipient=fc_get_u32(actor+PC_GRANT_ACTOR);
    award(recipient,payload,fc_pickup_amount(1,amount,0));

    /* The script can replace the recipient's class or private data. */
    uint32_t script=fc_get_u32(actor+PC_GRANT_SCRIPT);
    if (script && fc_get_u8(script) && !(fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_GRANT_NO_SCRIPT)) {
        uint32_t id=fc_get_u16(recipient+PC_ACTOR_NUMBER)&FC_GRANT_NUMBER_MASK;
        fc_run_expression(script,0,id,actor);
    }
    if (fc_get_u8(recipient+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER) return;
    uint32_t player=fc_get_u32(recipient+PC_ACTOR_PLAYER);
    fc_set_u16(player+PC_PLAYER_GRANT_LATCH,1);
    uint32_t proxy=fc_get_u32(recipient+PC_ACTOR_PROXY);
    if (proxy) {
        uint32_t placement[19]={0};
        placement[17]=proxy+PC_ACTOR_MODEL;
        ((uint8_t *)placement)[73]=64;
        fc_request_effect(recipient,200,placement,1,0);
    }
}

static void update_timer(uint32_t actor,uint32_t elapsed) {
    if (fc_grant_due(fc_get_u16(actor+PC_GRANT_TIMER))) grant(actor);
    uint16_t remaining=fc_grant_countdown(fc_get_u16(actor+PC_GRANT_TIMER),elapsed);
    fc_set_u16(actor+PC_GRANT_TIMER,remaining);
    if ((int16_t)remaining>0) return;
    uint32_t recipient=fc_get_u32(actor+PC_GRANT_ACTOR);
    if (!recipient || fc_get_u8(recipient+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER) return;
    uint32_t player=fc_get_u32(recipient+PC_ACTOR_PLAYER);
    fc_set_u16(player+PC_PLAYER_GRANT_LATCH,0);
    fc_clip_select(actor+PC_GRANT_CLIP,3,1,1);
    fc_set_u8(actor+PC_GRANT_MODE,FC_GRANT_CLOSING);
}

static void update_item(uint32_t actor,uint32_t elapsed) {
    uint32_t model=fc_get_u32(actor+PC_GRANT_ITEM_MODEL);
    if (fc_get_u32(model+PC_MODEL_ANIMATIONS)) {
        fc_clip_step(0,actor+PC_GRANT_ITEM_CLIP,elapsed,0);
        int16_t frame=fc_get_u16(actor+PC_GRANT_ITEM_CLIP+PC_ANIM_FRAME);
        fc_frame_bounds(actor+PC_GRANT_ITEM_MODEL,frame);
    }
    FcGrantSpin spin=fc_grant_spin(fc_get_u8(actor+PC_GRANT_PAYLOAD),elapsed);
    uint32_t yaw=(fc_get_u16(actor+PC_GRANT_YAW)+spin.step)&FC_HINGE_TURN_MASK;
    fc_set_u16(actor+PC_GRANT_YAW,yaw);
    fc_rotate_axes(fc_game_pointer(actor+PC_GRANT_ITEM_BASIS),FC_WORLD_ROTATION,yaw,0,0,pc_quarter_wave());
}

static void update_pad(uint32_t actor,uint32_t elapsed) {
    if (fc_get_u8(actor+PC_GRANT_MODE)==FC_GRANT_ACTIVE) update_timer(actor,elapsed);
    if (fc_grant_show_item(fc_get_u8(actor+PC_GRANT_MODE))) update_item(actor,elapsed);
    uint32_t packet=fc_clip_step(actor,actor+PC_GRANT_CLIP,elapsed,0);
    fc_frame_bounds(actor+PC_ACTOR_MODEL,(int16_t)fc_get_u16(actor+PC_GRANT_CLIP+PC_ANIM_FRAME));
    fc_wreckage_motion(0);
    FcGrantEvent event=fc_grant_event(packet);
    if (event.change) {
        FcGrantDelay delay={0};
        if (event.mode==FC_GRANT_WAITING) delay=fc_grant_delay(fc_get_u16(actor+PC_GRANT_DELAY));
        fc_set_u8(actor+PC_GRANT_MODE,event.mode);
        if (delay.enabled) fc_set_u32(actor+PC_GRANT_REMAINING,delay.ticks);
    }
    /* A newly scheduled delay consumes this tick. A negative authored
       delay leaves the pad waiting without consuming its counter. */
    if (fc_get_u8(actor+PC_GRANT_MODE)!=FC_GRANT_WAITING ||
        (int16_t)fc_get_u16(actor+PC_GRANT_DELAY)<0) return;
    FcGrantRearm next=fc_grant_rearm(fc_get_u32(actor+PC_GRANT_REMAINING),elapsed);
    fc_set_u32(actor+PC_GRANT_REMAINING,next.remaining);
    if (next.reset) {
        fc_clip_select(actor+PC_GRANT_CLIP,0,1,0);
        fc_set_u8(actor+PC_GRANT_MODE,FC_GRANT_IDLE);
    }
}

static uint32_t draw_pad(FcActorMessage message) {
    uint32_t actor=message.actor;
    if (!fc_grant_show_item(fc_get_u8(actor+PC_GRANT_MODE))) return fc_common_actor_method(message);
    if (fc_get_u8(actor+PC_ACTOR_FLAGS)&32) return 0;
    fc_common_actor_method(message);
    uint32_t attributes=0;
    if ((fc_get_u8(actor+PC_GRANT_PAYLOAD)&240) && (fc_get_u8(PC_MISSION_CLOCK)&128))
        attributes=0x2000000;
    return fc_wide_model(actor+PC_GRANT_ITEM_MODEL,&attributes,1);
}

uint32_t fc_supply_pad_method(FcActorMessage message) {
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return 308;
    case FC_ACTOR_INIT_METHOD: initialize_pad(message); return 0;
    case FC_ACTOR_QUERY_METHOD: return pad_query(message.actor,message.argument);
    case FC_ACTOR_TICK_METHOD: update_pad(message.actor,message.argument); return 0;
    case FC_ACTOR_DRAW_METHOD: return draw_pad(message);
    default: return fc_common_actor_method(message);
    }
}
