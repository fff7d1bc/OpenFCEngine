/* Point shots test individual ribbon leaves. Chains clip the whole segment
   against walls and remember the actors already hit by that request. */
#include "weapon_effects.h"
#include "rewrite_area_layout.h"
#include "rewrite_dispatch_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/physics/terrain_ray.h"
#include "math/native_geometry.h"
#include "math/native_math.h"
#include "math/normal_table.h"
#include "platform/records.h"
#include "rendering/effects/effect_callbacks.h"
#include "rendering/effects/effect_request.h"
#include "rendering/effects/record_pool.h"
#include "rendering/models/model_draw.h"

static uint32_t signed_half(uint32_t key) {
    return (uint32_t)(int16_t)fc_get_u16(key);
}

static FcVector vector_at(uint32_t key) {
    return (FcVector){fc_get_u32(key),fc_get_u32(key+4),fc_get_u32(key+8)};
}

static FcVector difference(FcVector a,FcVector b) {
    return (FcVector){a.x-b.x,a.y-b.y,a.z-b.z};
}

static uint32_t squared(FcVector v) {
    return fc_fixed_product(v.x,v.x)+fc_fixed_product(v.y,v.y)+fc_fixed_product(v.z,v.z);
}

static int within_axes(FcVector v,int32_t limit) {
    return (int32_t)fc_magnitude32(v.x)<limit && (int32_t)fc_magnitude32(v.y)<limit &&
           (int32_t)fc_magnitude32(v.z)<limit;
}

static void mark(uint32_t key,unsigned bits) {
    fc_set_u8(key,fc_get_u8(key)|bits);
}

/* A nonzero socket forces admission. Visit all views even when an
   earlier player already sees the shot. Each visit uses the live count. */
static int point_visible(uint32_t model,uint8_t socket) {
    int visible=socket!=0;
    for (int32_t i=0;i<(int32_t)fc_get_u32(PC_PLAYER_COUNT);i++) {
        uint32_t center[3];
        fc_effect_center(i,center);
        uint32_t distance[3];
        for (unsigned j=0;j<3;j++)
            distance[j]=fc_get_u32(model+PC_SHAPE_X+4*j)-center[j];
        if (fc_point_in_range(fc_vector_length(distance))) visible=1;
    }
    return visible;
}

static void set_recipient(uint32_t node,uint32_t target) {
    fc_set_u32(node+PC_AREA_RECIPIENT,target);
    if (target) fc_set_u32(node+PC_AREA_RECIPIENT_ID,fc_get_u32(target+PC_ACTOR_ID));
}

void fc_shot_point(uint32_t source,uint32_t parent,uint32_t target,uint32_t model,
                   uint8_t socket,uint32_t amount) {
    if (!point_visible(model,socket)) return;
    uint32_t node=fc_get_u32(PC_AREA_POINTS+PC_AREA_LIST_FIRST);
    for (;node;node=fc_get_u32(node+PC_AREA_NEXT)) {
        if (fc_get_u32(node+PC_AREA_SOURCE)!=source ||
            (fc_get_u8(node+PC_POINT_FLAGS)&FC_AREA_ENDING)) continue;
        fc_set_u32(node+PC_AREA_REMAINING,FC_POINT_DURATION);
        set_recipient(node,target);
        return;
    }
    node=fc_take_record(PC_AREA_POINTS);
    if (!node) return;
    fc_set_u32(node+PC_AREA_PARENT,parent);
    fc_set_u32(node+PC_AREA_SOURCE,source);
    set_recipient(node,target);
    if (source) fc_set_u32(node+PC_AREA_SOURCE_ID,fc_get_u32(source+PC_ACTOR_ID));

    uint32_t placement[19]={0};
    uint8_t *bytes=(uint8_t *)placement;
    if (model) {
        placement[17]=model;
        bytes[73]=64;
    }
    if ((int8_t)socket>=0) {
        bytes[72]=socket;
        bytes[73]|=32;
        fc_model_socket(model,socket,fc_game_pointer(node+PC_AREA_ORIGIN));
    }
    uint32_t bank=fc_matches_player_impact(source);
    uint32_t code=pc_shot_field(amount,PC_SHOT_SOURCE_EFFECT);
    uint32_t mode=PC_FX_MODES+fc_effect_bank_offset(bank,fc_get_u8(code));
    fc_set_u8(mode,fc_get_u8(mode)&~4);
    fc_set_u32(node+PC_AREA_CALLBACK,FC_FX_POINT);
    fc_set_u32(node+PC_AREA_HANDLER,node);
    fc_set_u32(node+PC_AREA_REMAINING,FC_POINT_DURATION);
    if (fc_request_effect(source,fc_get_u8(code),bytes[73]?placement:NULL,
                          bank,node+PC_AREA_HANDLER)) {
        fc_set_u16(node+PC_AREA_AMOUNT,fc_get_u16(amount));
        fc_set_u8(node+PC_AREA_IMPACT_EFFECT,fc_get_u8(pc_shot_field(amount,PC_SHOT_POINT_EFFECT)));
        fc_set_u8(node+PC_POINT_FLAGS,0);
    } else fc_set_u8(node+PC_POINT_FLAGS,FC_AREA_RELEASE);
}

static void send_impact(uint32_t target,uint32_t node,uint32_t source,uint32_t id,uint8_t kind) {
    FcActorImpact impact={.id=id,.source=source,.amount=fc_get_u16(node+PC_AREA_AMOUNT),.kind=kind};
    fc_actor_dispatch(fc_get_u32(target+PC_ACTOR_METHOD),fc_impact_message(target,&impact,0));
}

static void point_contact(uint32_t node,uint32_t target,uint32_t leaf) {
    if (!target) return;
    FcVector delta=difference(vector_at(leaf+PC_LEAF_X),vector_at(target+PC_ACTOR_BOUND_CENTER));
    uint32_t radius=signed_half(leaf+PC_LEAF_RADIUS)+signed_half(target+PC_AREA_ACTOR_RADIUS);
    if (!fc_area_contact(squared(delta),fc_area_radius_squared(radius))) return;
    uint32_t source=fc_get_u32(node+PC_AREA_SOURCE);
    send_impact(target,node,source,fc_get_u16(source+PC_ACTOR_NUMBER),FC_POINT_IMPACT_KIND);
    /* A recipient can change the request. Read flags after the leaf write. */
    fc_set_u8(leaf+PC_LEAF_LIFE,FC_POINT_HIT_LIFE);
    FcPointHit hit=fc_point_after_hit(fc_get_u8(node+PC_POINT_FLAGS));
    if (hit.write) fc_set_u8(node+PC_POINT_FLAGS,hit.flags);
}

static int point_nearby(uint32_t actor,uint32_t source) {
    if ((int32_t)fc_get_u32(actor+PC_ACTOR_ID)<=0) return 0;
    uint8_t kind=fc_get_u8(actor+PC_ACTOR_CLASS);
    /* Class 25 is tested even for a friendly or otherwise excluded actor. */
    if (kind!=25 && (fc_get_u16(actor+PC_ACTOR_NUMBER)==fc_get_u16(source+PC_ACTOR_NUMBER) ||
        (fc_get_u8(actor+PC_ACTOR_FLAGS)&FC_ACTOR_REJECT_HITS) ||
        fc_get_u8(actor+PC_ACTOR_TEAM)==fc_get_u8(source+PC_ACTOR_TEAM) ||
        kind==FC_CLASS_SHOT || kind==FC_CLASS_SPLIT || kind==FC_CLASS_MINE)) return 0;
    FcVector delta=difference(vector_at(actor+PC_ACTOR_BOUND_CENTER),
                              vector_at(source+PC_ACTOR_BOUND_CENTER));
    return within_axes(delta,FC_POINT_AXIS_LIMIT);
}

static uint32_t scaled_radius(uint32_t leaf) {
    return signed_half(leaf+PC_LEAF_RADIUS)<<4;
}

static uint32_t issue_impact(uint32_t node,uint32_t leaf,FcVector point) {
    uint32_t placement[19]={0};
    placement[0]=scaled_radius(leaf);
    placement[4]=point.x;
    placement[5]=point.y;
    placement[6]=point.z;
    ((uint8_t *)placement)[73]=5;
    uint32_t bank=fc_matches_player_impact(fc_get_u32(node+PC_AREA_SOURCE));
    return fc_request_effect(0,fc_get_u8(node+PC_AREA_IMPACT_EFFECT),placement,bank,0);
}

static void point_step(uint32_t owner,uint32_t node) {
    uint32_t from=node+PC_AREA_ORIGIN;
    for (uint32_t leaf=fc_get_u32(owner+PC_RIBBON_FIRST_LEAF);leaf;leaf=fc_get_u32(leaf+PC_LEAF_NEXT)) {
        if (!(fc_get_u8(node+PC_POINT_FLAGS)&FC_AREA_SKIP_CONTACT) &&
            (int8_t)fc_get_u8(leaf+PC_LEAF_LIFE)<=0) {
            /* The explicit target is tested first, even if it also
               appears in the current active roster. */
            point_contact(node,fc_get_u32(node+PC_AREA_RECIPIENT),leaf);
            for (int32_t i=0;i<(int32_t)fc_get_u32(PC_ACTIVE_COUNT);i++) {
                uint32_t actor=fc_get_u32(PC_ACTIVE_SLOTS+4u*i);
                if (point_nearby(actor,fc_get_u32(node+PC_AREA_SOURCE)))
                    point_contact(node,actor,leaf);
            }
        }
        FcVector hit;
        if (fc_cast_ray(fc_game_pointer(from),fc_game_pointer(leaf+PC_LEAF_X),&hit,NULL,1)) {
            mark(leaf+PC_LEAF_FLAGS,1);
            issue_impact(node,leaf,hit);
            break;
        }
        from=leaf+PC_LEAF_X;
    }
}

static uint32_t chain_target_at(uint32_t node,unsigned slot) {
    return fc_get_u32(pc_chain_target(node,slot));
}

static int remember_target(uint32_t node,uint32_t actor) {
    uint8_t count=fc_get_u8(node+PC_CHAIN_TARGET_COUNT);
    if (fc_chain_target(node,count,actor,chain_target_at)!=FC_CHAIN_NEW) return 0;
    fc_set_u32(pc_chain_target(node,count),actor);
    fc_set_u8(node+PC_CHAIN_TARGET_COUNT,count+1);
    return 1;
}

static void chain_effect(uint32_t node,uint32_t leaf,FcVector point) {
    fc_set_u32(PC_AREA_PENDING_SOURCE,fc_get_u32(node+PC_AREA_SOURCE));
    uint32_t effect=issue_impact(node,leaf,point);
    /* Effect creation can change the source. Mark the resulting effect
       for its current player, following player proxies to their owner. */
    uint32_t source=fc_get_u32(node+PC_AREA_SOURCE);
    if (effect && source) {
        uint8_t kind=fc_get_u8(source+PC_ACTOR_CLASS);
        if (kind==FC_CLASS_PLAYER_PROXY) source=fc_get_u32(source+PC_PROXY_OWNER);
        else if (kind!=FC_CLASS_PLAYER) source=0;
        uint32_t player=source?fc_get_u32(source+PC_ACTOR_PLAYER):0;
        if (player) mark(effect+PC_FX_MODE,fc_get_u8(player+PC_PLAYER_INDEX)?16:8);
    }
    fc_set_u32(PC_AREA_PENDING_SOURCE,0);
}

static void wall_impact(uint32_t node,uint32_t head,FcVector hit) {
    FcChainWall wall=fc_chain_wall(fc_get_u8(node+PC_CHAIN_WALL_WAIT));
    fc_set_u8(node+PC_CHAIN_WALL_WAIT,wall.remaining);
    if (wall.issue) {
        chain_effect(node,head,hit);
        /* Even a failed creation consumes this attempt. */
        fc_set_u8(node+PC_CHAIN_WALL_WAIT,FC_CHAIN_WALL_DELAY);
    }
}

static void place_leaf(uint32_t leaf,FcVector hit) {
    fc_set_u32(leaf+PC_LEAF_X,hit.x);
    fc_set_u32(leaf+PC_LEAF_Y,hit.y);
    fc_set_u32(leaf+PC_LEAF_Z,hit.z);
}

/* Return the end of the remaining segment. A single leaf still reports a
   wall impact when ending. An ending head of a longer chain is only marked. */
static uint32_t clip_chain(uint32_t owner,uint32_t node,uint32_t head,uint32_t tail) {
    uint32_t origin=node+PC_AREA_ORIGIN;
    FcVector hit;
    if (!fc_cast_ray(fc_game_pointer(origin),fc_game_pointer(tail+PC_LEAF_X),&hit,NULL,1))
        return tail;
    int ending=fc_get_u8(node+PC_CHAIN_FLAGS)&FC_AREA_ENDING;
    if (head==tail) {
        if (ending) mark(head+PC_LEAF_FLAGS,1);
        else place_leaf(head,hit);
        wall_impact(node,head,hit);
        return 0;
    }
    FcVector start=vector_at(origin);
    uint32_t wall=fc_root_q16(squared(difference(hit,start)))>>4;
    uint32_t first=fc_root_q16(squared(difference(vector_at(head+PC_LEAF_X),start)))>>4;
    uint32_t left=wall-first;
    if ((int32_t)left<0) {
        if (ending) mark(head+PC_LEAF_FLAGS,1);
        else {
            place_leaf(head,hit);
            mark(fc_get_u32(head+PC_LEAF_NEXT)+PC_LEAF_FLAGS,1);
            wall_impact(node,head,hit);
        }
        return 0;
    }
    uint32_t leaf=head;
    while (leaf && (int32_t)left>=0) {
        leaf=fc_get_u32(leaf+PC_LEAF_NEXT);
        left-=signed_half(owner+PC_RIBBON_SPACING);
    }
    if (!leaf) return tail;
    uint32_t next=fc_get_u32(leaf+PC_LEAF_NEXT);
    if (next) {
        mark(next+PC_LEAF_FLAGS,1);
        wall_impact(node,head,hit);
    }
    place_leaf(leaf,hit);
    return leaf;
}

static int chain_nearest(uint32_t actor,uint32_t head,uint32_t tail,FcVector *point) {
    FcVector first=vector_at(head+PC_LEAF_X),last=vector_at(tail+PC_LEAF_X);
    FcVector direction=difference(last,first);
    if (!within_axes(direction,FC_CHAIN_AXIS_LIMIT)) return 0;
    fc_normalize(&direction,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
    FcVector center=vector_at(actor+PC_ACTOR_BOUND_CENTER);
    uint32_t projection=fc_dot(difference(center,last),direction).sum;
    if (fc_chain_uses_tail(projection)) *point=last;
    else {
        /* The head is excluded. Interior projections start at the tail. */
        if (!fc_chain_past_head(fc_dot(difference(center,first),direction).sum)) return 0;
        point->x=last.x+fc_fixed_product(direction.x,projection);
        point->y=last.y+fc_fixed_product(direction.y,projection);
        point->z=last.z+fc_fixed_product(direction.z,projection);
    }
    uint32_t radius=signed_half(actor+PC_AREA_ACTOR_RADIUS)+signed_half(tail+PC_LEAF_RADIUS);
    return fc_area_contact(squared(difference(center,*point)),fc_area_radius_squared(radius));
}

static void chain_step(uint32_t owner,uint32_t node) {
    uint32_t head=fc_get_u32(owner+PC_RIBBON_FIRST_LEAF);
    if (!head) return;
    uint32_t tail=head;
    while (fc_get_u32(tail+PC_LEAF_NEXT)) tail=fc_get_u32(tail+PC_LEAF_NEXT);
    tail=clip_chain(owner,node,head,tail);
    if (!tail || tail==head || (fc_get_u8(node+PC_CHAIN_FLAGS)&FC_AREA_SKIP_CONTACT)) return;
    for (int32_t i=0;i<(int32_t)fc_get_u32(PC_ACTIVE_COUNT);i++) {
        uint32_t source=fc_get_u32(node+PC_AREA_SOURCE);
        uint32_t id=source?fc_get_u16(source+PC_ACTOR_NUMBER):UINT32_MAX;
        uint32_t actor=fc_get_u32(PC_ACTIVE_SLOTS+4u*i);
        if (fc_get_u16(actor+PC_ACTOR_NUMBER)==id || (int32_t)fc_get_u32(actor+PC_ACTOR_ID)<=0)
            continue;
        FcVector point;
        if (!chain_nearest(actor,head,tail,&point) || !remember_target(node,actor)) continue;
        send_impact(actor,node,source,id,fc_get_u8(node+PC_CHAIN_IMPACT_KIND));
        chain_effect(node,tail,point);
    }
}

static uint32_t area_linked_request(uint32_t link) {
    return fc_get_u32(fc_get_u32(link+PC_FX_LINK_HANDLER));
}

static uint32_t area_request(uint32_t owner) {
    return area_linked_request(fc_get_u32(owner+PC_FX_ATTACHMENT));
}

static int area_ribbon(uint32_t owner) {
    uint32_t definition=fc_get_u32(owner+PC_FX_DEFINITION);
    return fc_get_u8(definition+PC_FX_DEF_KIND)==FC_AREA_RIBBON;
}

static int area_expired(uint32_t node,uint32_t elapsed) {
    uint32_t remaining=fc_get_u32(node+PC_AREA_REMAINING);
    FcAreaDeadline next=fc_area_deadline(remaining,elapsed);
    if (next.tick) fc_set_u32(node+PC_AREA_REMAINING,next.remaining);
    return next.expired;
}

static void area_timeout(uint32_t owner) {
    if (owner)
        fc_effect_dispatch(fc_get_u32(owner+PC_FX_METHOD),
                           (FcEffectMessage){.method=FC_FX_METHOD_FINAL,.owner=owner});
}

static inline void area_enable_ribbon(uint32_t owner) {
    uint32_t flags=fc_get_u16(owner+PC_RIBBON_FLAGS);
    fc_set_u16(owner+PC_RIBBON_FLAGS,(flags&0xfff7u)|1);
}

/* Even an expired chain checks for a detached source after the nested
   final notification. Wall handling sees the resulting ending flag. */
static void chain_tick(uint32_t owner,uint32_t elapsed) {
    if (!area_ribbon(owner)) return;
    uint32_t node=area_request(owner);
    if (area_expired(node,elapsed)) {
        mark(node+PC_CHAIN_FLAGS,FC_AREA_ENDING);
        area_timeout(owner);
    }
    if (!fc_get_u32(node+PC_AREA_SOURCE)) {
        mark(node+PC_CHAIN_FLAGS,FC_AREA_ENDING);
        mark(owner+PC_FX_FLAGS,1);
    }
    if (area_ribbon(owner)) chain_step(owner,node);
}

uint32_t fc_chain_attachment(FcEffectMessage message) {
    uint32_t owner=message.owner;
    switch (message.method) {
    case 1:
        chain_tick(owner,message.argument);
        break;
    case 2:
        mark(area_request(owner)+PC_CHAIN_FLAGS,FC_AREA_RELEASE);
        break;
    case 3:
        if (area_ribbon(owner)) area_enable_ribbon(owner);
        mark(owner+PC_FX_MODE,1);
        break;
    }
    return 0;
}

enum { AREA_FLOW=0x4a2c60 };

static void point_activate(uint32_t owner) {
    if (!area_ribbon(owner)) return;
    uint32_t mode=fc_get_u8(owner+PC_FX_MODE);
    uint32_t flags=fc_get_u16(owner+PC_RIBBON_FLAGS);
    uint32_t y=signed_half(owner+PC_RIBBON_FLOW+2);
    fc_set_u8(owner+PC_FX_MODE,mode&0xfbu);
    uint32_t x=signed_half(owner+PC_RIBBON_FLOW);
    fc_set_u16(owner+PC_RIBBON_FLAGS,(flags&0xfff7u)|1);
    uint32_t z=signed_half(owner+PC_RIBBON_FLOW+4);
    uint32_t square=fc_area_radius_squared(x)+fc_area_radius_squared(y)+fc_area_radius_squared(z);
    fc_set_u16(area_request(owner)+PC_POINT_FLOW,fc_root_q16(square)>>4);
}

static void point_tick(uint32_t owner,uint32_t elapsed) {
    if (!area_ribbon(owner)) return;
    uint32_t node=area_request(owner);
    if (area_expired(node,elapsed)) {
        mark(node+PC_POINT_FLAGS,FC_AREA_ENDING);
        area_timeout(owner);
        return;
    }
    if (!fc_get_u32(node+PC_AREA_SOURCE)) {
        mark(node+PC_POINT_FLAGS,FC_AREA_ENDING);
        mark(owner+PC_FX_FLAGS,1);
        return;
    }
    point_step(owner,node);
}

/* Transform the target direction into the attachment basis. Keep both
   fixed-point truncations before adding the owner's forward component. */
static uint32_t point_flow(uint32_t owner,uint32_t origin) {
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t node=area_linked_request(link);
    uint32_t basis=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
    uint32_t source=fc_get_u32(node+PC_AREA_SOURCE);
    if (!source || !basis) {
        fc_set_u16(AREA_FLOW,0);
        fc_set_u16(AREA_FLOW+2,0);
        fc_set_u16(AREA_FLOW+4,fc_get_u16(node+PC_POINT_FLOW));
        return AREA_FLOW;
    }
    uint32_t speed=fc_get_u32(source+PC_MOTION_SPEED)<<4;
    uint32_t recipient=fc_get_u32(node+PC_AREA_RECIPIENT);
    if (!recipient) {
        uint32_t dot=fc_dot(vector_at(source+PC_MOTION_DIRECTION),vector_at(basis+28)).sum;
        uint32_t forward=fc_area_project(dot,speed).value;
        fc_set_u16(AREA_FLOW+4,forward);
        fc_set_u16(AREA_FLOW+2,0);
        fc_set_u16(AREA_FLOW,0);
        fc_set_u16(AREA_FLOW+4,forward+fc_get_u16(node+PC_POINT_FLOW));
        return AREA_FLOW;
    }
    FcVector delta=difference(vector_at(recipient+PC_ACTOR_BOUND_CENTER),vector_at(origin));
    fc_normalize(&delta,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
    for (unsigned i=3;i--;) {
        uint32_t dot=fc_dot(delta,vector_at(basis+4+12*i)).sum;
        uint32_t flow=signed_half(node+PC_POINT_FLOW);
        fc_set_u16(AREA_FLOW+2*i,fc_area_project(dot,flow).value);
    }
    source=fc_get_u32(node+PC_AREA_SOURCE);
    uint32_t forward=fc_dot(vector_at(source+PC_MOTION_DIRECTION),vector_at(basis+28)).sum;
    uint32_t inherited=fc_area_project(forward,speed).value;
    fc_set_u16(AREA_FLOW+4,fc_get_u16(AREA_FLOW+4)+inherited);
    return AREA_FLOW;
}

uint32_t fc_point_attachment(FcEffectMessage message) {
    uint32_t owner=message.owner;
    switch (message.method) {
    case 1:
        point_tick(owner,message.argument);
        break;
    case 2:
        mark(area_request(owner)+PC_POINT_FLAGS,FC_AREA_RELEASE);
        break;
    case 3:
        point_activate(owner);
        break;
    case 4:
        if (message.extra==1) return point_flow(owner,message.argument);
        break;
    }
    return 0;
}
