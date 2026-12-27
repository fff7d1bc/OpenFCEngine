/* A trail owns a fixed pool of leaves. New leaves are prepended before
   the per-tick pass so they age and move on their first visit. */
#include "ribbon_internal.h"
#include "effect_callbacks.h"
#include "native_effectsvc.h"
#include "record_pool.h"
#include "sprites.h"
#include "gameplay/physics/floor.h"
#include "math/native_rng.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/native_packed.h"
#include "resources/game_pool.h"

static uint32_t attached_effect(uint32_t owner,unsigned method,uint32_t argument,unsigned extra) {
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t handler=link?fc_get_u32(link+PC_FX_LINK_HANDLER):0;
    if (!handler) return 0;
    FcEffectMessage message={.method=method,.owner=owner,.argument=argument,.extra=extra};
    return fc_effect_dispatch(fc_get_u32(handler+4),message);
}

/* The point attachment samples the new world position before jitter.
   It can override the flow or alter the sprite choice for this leaf. */
static void launch(uint32_t owner,uint32_t leaf,const uint32_t pose[12]) {
    uint32_t flow=attached_effect(owner,4,leaf+PC_LEAF_X,1);
    if (!flow) flow=owner+PC_RIBBON_FLOW;
    const uint32_t *basis=ribbon_local(owner)?fc_game_pointer(owner+PC_FX_POSE):pose;
    fc_model_batch(FC_MODEL_VECTOR,basis,fc_game_pointer(flow),
                   fc_game_pointer(leaf+PC_LEAF_VELOCITY),1);
    if (fc_get_u16(owner+PC_RIBBON_JITTER)) {
        for (unsigned j=0;j<3;j++) {
            uint32_t draw=fc_random_primary();
            int16_t amplitude=(int16_t)fc_get_u16(owner+PC_RIBBON_JITTER);
            uint32_t field=leaf+PC_LEAF_VELOCITY+2*j;
            fc_set_u16(field,fc_get_u16(field)+fc_ribbon_jitter(draw,amplitude));
        }
    }
}

static void begin_leaf(uint32_t owner,uint32_t leaf,const uint32_t point[3],
                       const uint32_t pose[12]) {
    fc_set_u16(leaf+PC_LEAF_FLAGS,0);
    for (unsigned j=0;j<3;j++) fc_set_u32(leaf+PC_LEAF_X+4*j,point[j]);
    fc_set_u16(leaf+PC_LEAF_RADIUS,fc_get_u16(owner+PC_FX_WIDTH));
    fc_set_u8(leaf+PC_LEAF_STAGE,0);
    for (unsigned c=0;c<3;c++)
        fc_set_u8(leaf+PC_LEAF_RED+c,fc_get_u8(pc_ribbon_color(owner,0,c)));
    fc_set_u8(leaf+PC_LEAF_LIFE,0);
    if ((int8_t)fc_get_u8(owner+PC_RIBBON_TEXTURE)<0) {
        fc_set_u8(leaf+PC_LEAF_FRAME_COUNT,FC_RIBBON_FRAME_COUNT);
        fc_set_u8(leaf+PC_LEAF_FIRST_FRAME,FC_RIBBON_FIRST_FRAME);
        fc_set_u16(leaf+PC_LEAF_INTERVAL,FC_RIBBON_INTERVAL);
        fc_set_u8(leaf+PC_LEAF_FRAME,FC_RIBBON_FIRST_FRAME);
        fc_set_u16(leaf+PC_LEAF_TIMER,FC_RIBBON_INTERVAL);
    }
    if (fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_MOVING) launch(owner,leaf,pose);
    if (fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_SPRITES) fc_spawn_ribbon_sprite(leaf);
}

static void offset(uint32_t owner,uint32_t source,const uint32_t pose[12],int fixed) {
    uint32_t point[3];
    uint8_t socket=fc_get_u8(owner+PC_FX_SELECTOR);
    if (source && socket<=3) fc_model_socket(source,socket,point);
    else memcpy(point,pose+9,sizeof point);
    for (unsigned j=0;j<3;j++)
        fc_set_u32(owner+PC_RIBBON_OFFSET+4*j,point[j]-(fixed?0:pose[9+j]));
}

static void start(uint32_t owner) {
    const uint32_t *pose=fc_game_pointer(fc_effect_source_pose(owner));
    uint32_t policy=fc_get_u16(owner+PC_FX_POLICY);
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t source=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
    if (policy&RIBBON_LOCAL_POLICY)
        fc_effect_anchor(source,policy,1,link,owner+PC_FX_POSE);
    else offset(owner,source,pose,fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_FIXED_OFFSET);
    attached_effect(owner,3,0,0);
    uint32_t leaf=fc_take_record(owner+PC_RIBBON_POOL);
    if (leaf) {
        uint32_t point[3];
        ribbon_tip(owner,pose,point);
        begin_leaf(owner,leaf,point,pose);
    }
}

static void release(uint32_t owner) {
    attached_effect(owner,2,0,0);
    if (fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_SPRITES) {
        uint32_t leaf=fc_get_u32(owner+PC_RIBBON_FIRST_LEAF);
        while (leaf) {
            fc_release_ribbon_sprite(leaf);
            leaf=fc_get_u32(leaf+PC_LEAF_NEXT);
        }
    }
    fc_release_record_pool(owner+PC_RIBBON_POOL);
    fc_pool_free(owner);
}

static void remove_owner(uint32_t owner) {
    fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)|FC_FX_REMOVE);
}

uint32_t fc_ribbon_effect(FcEffectMessage message) {
    uint32_t owner=message.owner;
    fc_prepare_effect(message);
    enum FcRibbonAction action=fc_ribbon_action(message.method);
    switch (action) {
    case FC_RIBBON_START:
        start(owner);
        return 1; /* An empty pool still acknowledges the request. */
    case FC_RIBBON_RELEASE:
        release(owner);
        return 0;
    case FC_RIBBON_STOP:
    case FC_RIBBON_MARK: {
        uint16_t flags=fc_get_u16(owner+PC_RIBBON_FLAGS)|FC_RIBBON_DRAIN;
        fc_set_u16(owner+PC_RIBBON_FLAGS,flags);
        FcRibbonStop stop=fc_ribbon_stop(action,flags);
        if (stop.remove) remove_owner(owner);
        return stop.acknowledge;
    }
    case FC_RIBBON_ACCEPT: return 1;
    case FC_RIBBON_IGNORE: return 0;
    default: return fc_common_effect_method(message);
    }
}

static void extend(uint32_t owner) {
    const uint32_t *pose=fc_game_pointer(fc_effect_source_pose(owner));
    uint32_t fixed[12];
    if (fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_FIXED_OFFSET) {
        memcpy(fixed,fc_game_pointer(owner+PC_FX_POSE),36);
        memcpy(fixed+9,fc_game_pointer(owner+PC_RIBBON_OFFSET),12);
        pose=fixed;
    } else {
        uint32_t policy=fc_get_u16(owner+PC_FX_POLICY);
        uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
        uint32_t source=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
        if (policy&RIBBON_LOCAL_POLICY)
            fc_effect_anchor(source,policy,1,link,owner+PC_FX_POSE);
        else offset(owner,source,pose,0);
    }
    if (fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_NO_EMISSION) return;
    uint32_t point[3],head=fc_get_u32(owner+PC_RIBBON_FIRST_LEAF);
    ribbon_tip(owner,pose,point);
    FcVector delta={
        point[0]-fc_get_u32(head+PC_LEAF_X),
        point[1]-fc_get_u32(head+PC_LEAF_Y),
        point[2]-fc_get_u32(head+PC_LEAF_Z)
    };
    uint32_t remaining=fc_shift_signed(fc_distance_value(fc_distance3(delta)),4);
    for (;;) {
        uint16_t spacing=fc_get_u16(owner+PC_RIBBON_SPACING);
        if (!spacing) break; /* No distance can be consumed. */
        FcRibbonSpacing gap=fc_ribbon_spacing(remaining,spacing);
        if (!gap.take) break;
        remaining=gap.remaining;
        uint32_t leaf=fc_take_record(owner+PC_RIBBON_POOL);
        if (!leaf) break; /* No records can be returned until aging begins. */
        begin_leaf(owner,leaf,point,pose);
    }
}

/* Advance at most one frame on a due timer, even when several whole
   intervals elapsed. Countdown expiration and floor marks are separate. */
static void animate(uint32_t leaf,uint32_t ticks) {
    uint16_t timer=fc_get_u16(leaf+PC_LEAF_TIMER)-ticks;
    fc_set_u16(leaf+PC_LEAF_TIMER,timer);
    if ((int16_t)timer>0) return;
    uint8_t first=fc_get_u8(leaf+PC_LEAF_FIRST_FRAME);
    FcRibbonFrame frame=fc_ribbon_frame(fc_get_u8(leaf+PC_LEAF_FRAME),first,
                                        fc_get_u8(leaf+PC_LEAF_FRAME_COUNT));
    fc_set_u8(leaf+PC_LEAF_FRAME,frame.wrap?first:frame.advanced);
    fc_set_u16(leaf+PC_LEAF_TIMER,fc_get_u16(leaf+PC_LEAF_INTERVAL));
}

static void tint(uint32_t owner,uint32_t leaf,uint32_t ticks) {
    uint8_t stage=fc_get_u8(leaf+PC_LEAF_STAGE);
    enum FcRibbonTint target=fc_ribbon_tint_target(stage);
    if (target==FC_RIBBON_FADED) return;
    bool pending=false;
    for (unsigned c=0;c<3;c++) {
        int16_t rate=(int16_t)fc_get_u16(pc_ribbon_rate(owner,stage,c));
        uint32_t increment=fc_ribbon_tint_step(rate,ticks);
        if (!increment) continue;
        uint8_t goal=target==FC_RIBBON_TO_BLACK?0:fc_get_u8(pc_ribbon_color(owner,stage+1,c));
        uint32_t field=leaf+PC_LEAF_RED+c;
        FcRibbonColor step=fc_ribbon_color(fc_get_u8(field),increment,goal);
        fc_set_u8(field,step.value);
        pending|=step.pending;
    }
    if (pending) return;
    fc_set_u8(leaf+PC_LEAF_STAGE,++stage);
    if (stage<FC_RIBBON_STAGES) {
        for (unsigned c=0;c<3;c++)
            fc_set_u8(leaf+PC_LEAF_RED+c,fc_get_u8(pc_ribbon_color(owner,stage,c)));
    }
}

static void move(uint32_t owner,uint32_t leaf,uint32_t elapsed) {
    int16_t acceleration=(int16_t)fc_get_u16(owner+PC_RIBBON_ACCELERATION);
    if (acceleration) {
        uint32_t delta=fc_ribbon_accumulate(acceleration,elapsed);
        fc_set_u16(leaf+PC_LEAF_VY,fc_get_u16(leaf+PC_LEAF_VY)+delta);
    }
    int16_t drag=(int16_t)fc_get_u16(owner+PC_RIBBON_DRAG);
    for (unsigned j=0;j<3;j++) {
        uint32_t speed=leaf+PC_LEAF_VELOCITY+2*j,field=leaf+PC_LEAF_X+4*j;
        int16_t velocity=(int16_t)fc_get_u16(speed);
        if (drag) {
            velocity=(int16_t)fc_ribbon_damp(velocity,drag);
            fc_set_u16(speed,velocity);
        }
        fc_set_u32(field,fc_ribbon_position(fc_get_u32(field),velocity,elapsed));
    }
}

static void mark_leaf(uint32_t leaf) {
    fc_set_u8(leaf+PC_LEAF_FLAGS,fc_get_u8(leaf+PC_LEAF_FLAGS)|FC_LEAF_MARKED);
}

static void age(uint32_t owner,uint32_t ticks,uint32_t width_step) {
    uint32_t previous=0,leaf=fc_get_u32(owner+PC_RIBBON_FIRST_LEAF);
    uint8_t previous_stage=FC_RIBBON_STAGES;
    bool retire_tail=false;
    while (leaf) {
        uint32_t next=fc_get_u32(leaf+PC_LEAF_NEXT);
        FcRibbonCountdown count=fc_ribbon_countdown(fc_get_u8(leaf+PC_LEAF_LIFE));
        if (count.decrement) fc_set_u8(leaf+PC_LEAF_LIFE,count.remaining);
        if (count.mark) mark_leaf(leaf);
        if (fc_get_u8(leaf+PC_LEAF_FLAGS)&FC_LEAF_MARKED) retire_tail=true;

        animate(leaf,ticks);
        tint(owner,leaf,ticks);
        fc_set_u16(leaf+PC_LEAF_RADIUS,fc_get_u16(leaf+PC_LEAF_RADIUS)+width_step);
        if (fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_MOVING) move(owner,leaf,ticks<<4);
        if (fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_SPRITES) fc_update_ribbon_sprite(leaf);

        if (retire_tail || fc_ribbon_expired(previous_stage,fc_get_u8(leaf+PC_LEAF_STAGE))) {
            if (fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_SPRITES) fc_release_ribbon_sprite(leaf);
            fc_return_record(owner+PC_RIBBON_POOL,previous,leaf);
            if (!fc_get_u32(owner+PC_RIBBON_FIRST_LEAF) &&
                (fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_RETIRE_EMPTY)) {
                remove_owner(owner);
                return;
            }
        } else {
            /* A floor collision retires the tail on its next visit. */
            if (fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_CHECK_FLOOR) {
                uint32_t height=fc_floor_height(fc_game_pointer(leaf+PC_LEAF_X),NULL,NULL,NULL);
                if ((int32_t)fc_get_u32(leaf+PC_LEAF_Y)<(int32_t)height) mark_leaf(leaf);
            }
            previous=leaf;
        }
        /* Even a retired leaf supplies its stage to its neighbor. */
        previous_stage=fc_get_u8(leaf+PC_LEAF_STAGE);
        leaf=next;
    }
}

void fc_update_ribbons(uint32_t owner,uint32_t ticks) {
    for (;owner;owner=fc_get_u32(owner+PC_FX_NEXT)) {
        if (fc_get_u8(owner+PC_FX_FLAGS)&FC_FX_DEFER) continue;
        if (fc_get_u32(owner+PC_RIBBON_FIRST_LEAF)) {
            int16_t rate=(int16_t)fc_get_u16(owner+PC_RIBBON_WIDTH_RATE);
            extend(owner);
            age(owner,ticks,fc_ribbon_accumulate(rate,ticks<<4));
        } else if (fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_RETIRE_EMPTY) {
            remove_owner(owner);
        }
    }
}
