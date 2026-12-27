/* Vehicle navigation and route publication on the game clock. */
#include "gameplay/combat/actor_search.h"
#include "gameplay/physics/floor.h"
#include "math/native_rng.h"
#include "native_route_policy.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "rewrite_route_layout.h"
#include "rewrite_navigation.h"
#include "math/native_vector.h"
#include "platform/records.h"
#include "math/rewrite_angles.h"
#include "math/native_geometry.h"

/* Distance and angle arithmetic wraps at 32 bits after sign extension. */
static uint32_t route_value(uint32_t key) { return (int16_t)fc_get_u16(key); }

static uint32_t first_node(uint32_t graph,uint32_t position) {
    int32_t count=(int32_t)route_value(graph+PC_ROUTE_COUNT);
    uint32_t x=fc_shift_signed(fc_get_u32(position),8);
    uint32_t z=fc_shift_signed(fc_get_u32(position+8),8);
    for (int32_t i=0;i<count;i++) {
        uint32_t node=pc_route_node(graph,(uint32_t)i);
        if (route_value(node+PC_NODE_X)==x && route_value(node+PC_NODE_Z)==z) return (uint32_t)i;
    }
    return UINT32_MAX;
}

/* Heading can be locked independently of the three position corrections.
   Angular and positional channels use different weights. */
void fc_sample_route_corner(uint32_t route,uint32_t distance,uint32_t actor) {
#ifdef FC_TEST_ROUTE
    fc_test_route_corner(route,actor);
#endif
    uint32_t extent=route_value(route+PC_ROUTE_TURN_EXTENT)<<8;
    if (fc_get_u16(route+PC_ROUTE_BANK) && (fc_get_u32(route+PC_ROUTE_FLAGS)&FC_ROUTE_TURN)) {
        uint32_t gap=fc_route_gap(extent,distance);
        uint32_t fraction=fc_route_fraction(gap,extent);
        uint32_t amount=route_value(route+PC_ROUTE_BANK)<<16;
        fc_set_u16(route+PC_ROUTE_BANK_AMOUNT,(fc_fixed_product(fraction,amount)>>16)&4095);
    }
    uint32_t yaw=route_value(route+PC_ROUTE_YAW_CHANGE);
    if (yaw) {
        if (!(fc_get_u32(route+PC_ROUTE_FLAGS)&FC_ROUTE_LOCK_YAW)) {
            uint32_t offset=fc_route_heading(yaw,route_value(route+PC_ROUTE_TURN_SCALE),extent+distance);
            fc_set_u16(route+PC_ROUTE_YAW,(offset+route_value(route+PC_ROUTE_START_YAW))&4095);
        }
        uint32_t weight=fc_route_weight(fc_route_gap(extent,distance),route_value(route+PC_ROUTE_TURN_SCALE));
        for (unsigned i=0;i<3;i++) {
            uint32_t axis=route_value(route+PC_ROUTE_BLEND+2*i)<<8;
            uint32_t position=actor+PC_ACTOR_X+4*i;
            fc_set_u32(position,fc_get_u32(position)+fc_fixed_product(weight,axis));
        }
    }
    if (fc_get_u16(route+PC_ROUTE_PITCH_CHANGE)) {
        uint32_t scale=route_value(route+PC_ROUTE_TURN_SCALE)<<10;
        uint32_t factor=fc_fixed_product(scale,fc_shift_signed(extent+distance,1));
        uint32_t pitch=route_value(route+PC_ROUTE_PITCH_CHANGE)<<16;
        uint32_t offset=fc_shift_signed(fc_fixed_product(factor,pitch),16);
        fc_set_u16(route+PC_ROUTE_PITCH,(fc_get_u16(route+PC_ROUTE_START_PITCH)+offset)&4095);
    }
}

static void ascend(uint32_t route,uint32_t elapsed,uint32_t actor) {
    uint32_t length=route_value(route+PC_ROUTE_LENGTH);
    uint32_t progress=fc_get_u32(route+PC_ROUTE_PROGRESS);
    uint32_t y=fc_get_u32(actor+PC_ACTOR_Y);
    uint32_t factor=fc_route_ascent(length,progress);
    uint32_t rise=route_value(route+PC_ROUTE_DY)<<8;
    uint32_t base=route_value(route+PC_ROUTE_Y)<<4;
    uint32_t target=((route_value(route+PC_ROUTE_HEIGHT)+base)<<4)+fc_fixed_product(factor,rise);
    if ((int32_t)y<(int32_t)target) y+=fc_shift_signed(route_value(route+PC_ROUTE_SPEED)*elapsed,1);
    if ((int32_t)y<(int32_t)target) fc_set_u32(actor+PC_ACTOR_Y,y);
    else {
        /* Completion signals the controller without snapping or overshooting. */
        uint32_t flags=fc_get_u32(route+PC_ROUTE_FLAGS);
        fc_set_u16(route+PC_ROUTE_TIMER,0);
        fc_set_u32(route+PC_ROUTE_FLAGS,flags&~(uint32_t)FC_ROUTE_ASCEND);
        fc_set_u16(route+PC_ROUTE_TARGET_SPEED,fc_get_u16(route+PC_ROUTE_SPEED));
        fc_set_u32(actor+PC_VEHICLE_SPEED,1);
    }
}
static void descend(uint32_t route,uint32_t elapsed,uint32_t actor) {
    uint32_t y=fc_get_u32(actor+PC_ACTOR_Y);
    uint32_t floor=fc_ranked_floor(fc_game_pointer(actor+PC_ACTOR_X),-1);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    if (model) {
        /* Place the bottom of the current pose's first box at floor height. */
        uint32_t pose=route_value(actor+PC_ACTOR_MODEL+PC_SHAPE_FRAME);
        uint32_t boxes=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
        uint32_t box=pc_contact_boxes(boxes,pose);
        uint32_t center=route_value(box+PC_BOX_CENTER+2);
        uint32_t extent=route_value(box+PC_BOX_EXTENT+2);
        floor+=(extent-center)<<4;
    }
    if ((int32_t)y>(int32_t)floor) y-=fc_shift_signed(route_value(route+PC_ROUTE_SPEED)*elapsed,1);
    if ((int32_t)y<=(int32_t)floor) {
        y=floor;
        fc_set_u32(route+PC_ROUTE_FLAGS,fc_get_u32(route+PC_ROUTE_FLAGS)|FC_ROUTE_ASCEND);
    }
    fc_set_u32(actor+PC_ACTOR_Y,y);
}

int fc_update_route_altitude(uint32_t route,uint32_t elapsed,uint32_t actor) {
    switch (fc_route_motion(fc_get_u32(route+PC_ROUTE_FLAGS))) {
    case FC_ROUTE_RISING: ascend(route,elapsed,actor); return 1;
    case FC_ROUTE_DESCENDING: descend(route,elapsed,actor); return 1;
    default: return 0;
    }
}

/* A positive threshold or a failed actor search can turn this junction
   into a random choice. Modes 6 and 14 name a node and skip the search. */
static unsigned resolve_mode(uint32_t route,uint32_t actor) {
    unsigned mode=fc_route_mode(fc_get_u32(route+PC_ROUTE_FLAGS));
    if (!mode) return 0;
    if ((int16_t)fc_get_u16(route+PC_ROUTE_DRAW_THRESHOLD)>0) {
        uint32_t draw=fc_random_primary()&4095;
        if ((int32_t)draw<(int32_t)route_value(route+PC_ROUTE_DRAW_THRESHOLD)) return 0;
    }
    unsigned selector=fc_route_selector(mode);
    if (selector==FC_ROUTE_NODE_SELECTOR) return mode;
    uint32_t target=fc_get_u32(route+PC_ROUTE_TARGET);
    if (target && fc_get_u32(route+PC_ROUTE_TARGET_ID)==fc_get_u32(target+PC_ACTOR_ID)) {
        /* Both possible range outcomes clear a matching cache. A reused
           slot with a mismatched identity survives unchanged. */
        fc_set_u32(route+PC_ROUTE_TARGET,0);
    }
    if (!fc_get_u32(route+PC_ROUTE_TARGET)) {
        uint32_t radius=route_value(route+PC_ROUTE_RANGE)<<4;
        uint32_t value=route_value(route+PC_ROUTE_SELECTOR);
        target=fc_find_target(actor,(FcTargetQuery){selector,value,FC_SEARCH_RANGE,radius,0xffff0000u,0});
        fc_set_u32(route+PC_ROUTE_TARGET,target);
        if (!target) return 0;
        fc_set_u32(route+PC_ROUTE_TARGET_ID,fc_get_u32(target+PC_ACTOR_ID));
    }
    return mode;
}

/* Test history before the gate. The immediate return loses outright,
   the older node remains a last resort even when closed. */
static enum FcRouteScore admission(uint32_t route,uint32_t graph,uint32_t candidate) {
    if (candidate==FC_NODE_UNUSED) return FC_ROUTE_UNUSED;
    for (unsigned age=0;age<2;age++) {
        if (candidate!=route_value(route+PC_ROUTE_PREVIOUS+2*age)) continue;
        enum FcRouteScore score=fc_route_revisit(age,fc_get_u8(route+PC_ROUTE_FLAGS));
        if (score!=FC_ROUTE_EVALUATE) return score;
    }
    uint32_t node=pc_route_node(graph,candidate);
    return fc_get_u8(node+PC_NODE_LINKS)&FC_NODE_CLOSED?FC_ROUTE_BLOCKED:FC_ROUTE_EVALUATE;
}

typedef struct {
    uint32_t route,graph,junction;
    unsigned mode,leader;
    int32_t scores[FC_ROUTE_EXITS];
} Junction;
static uint32_t direction_score(const Junction *j,uint32_t exit,int node_target) {
    uint32_t x,z,dx,dz;
    if (node_target) {
        uint32_t target=pc_route_node(j->graph,route_value(j->route+PC_ROUTE_SELECTOR));
        x=route_value(j->junction+PC_NODE_X);
        z=route_value(j->junction+PC_NODE_Z);
        dz=route_value(target+PC_NODE_Z)-z;
        dx=route_value(target+PC_NODE_X)-x;
    } else {
        uint32_t actor=fc_get_u32(j->route+PC_ROUTE_TARGET);
        x=route_value(j->junction+PC_NODE_X);
        dx=fc_shift_signed(fc_get_u32(actor+PC_ACTOR_X),8)-x;
        dz=fc_shift_signed(fc_get_u32(actor+PC_ACTOR_Z),8);
        z=route_value(j->junction+PC_NODE_Z);
        dz-=z;
    }
    uint32_t vx=route_value(exit+PC_NODE_X)-x;
    uint32_t vz=route_value(exit+PC_NODE_Z)-z;
    uint32_t dot=fc_route_projection(vx,vz,dx,dz,j->mode);
    return fc_route_direction_score((int32_t)dot<0,fc_bit_index(fc_magnitude32(dot)));
}

static int32_t score_exit(const Junction *j,unsigned slot,uint32_t candidate) {
    enum FcRouteScore allowed=admission(j->route,j->graph,candidate);
    if (allowed!=FC_ROUTE_EVALUATE) return allowed;
    uint32_t node=pc_route_node(j->graph,candidate);
    uint32_t score=FC_ROUTE_UNUSED;
    switch (fc_route_method(fc_route_policy(j->mode))) {
    case FC_ROUTE_DRAW:
#ifdef FC_TEST_JUNCTION
        fc_test_route_draw(slot,FC_ROUTE_EXITS);
#else
        (void)slot;
#endif
        score=fc_random_primary()&65535;
        break;
    case FC_ROUTE_TO_NODE: score=direction_score(j,node,1); break;
    case FC_ROUTE_TO_ACTOR: score=direction_score(j,node,0); break;
    case FC_ROUTE_DISABLED: break;
    }
    /* A draw can change the traffic at this exit. */
    return (int32_t)fc_route_load(score,fc_get_u8(node+PC_NODE_TAIL));
}

static FcRouteOffer offer(void *ctx,unsigned exit) {
    Junction *j=ctx;
    int32_t incumbent=j->leader==FC_ROUTE_EXITS?FC_ROUTE_UNUSED:j->scores[j->leader];
    return (FcRouteOffer){j->scores[exit],incumbent};
}
static uint32_t break_tie(void *ctx) {
#ifdef FC_TEST_JUNCTION
    fc_test_route_draw(FC_ROUTE_EXITS,((Junction *)ctx)->leader);
#else
    (void)ctx;
#endif
    return fc_random_primary();
}
static void select_exit(void *ctx,unsigned exit) {
    ((Junction *)ctx)->leader=exit;
}

/* Snapshot the four links after deciding the target. Score in file
   order, then rank in reverse with a fresh draw for every tie. */
static uint32_t choose_exit(uint32_t route,uint32_t actor,uint32_t junction) {
#ifdef FC_TEST_ROUTE
    fc_test_route_pick(route,actor,junction,0);
#endif
    unsigned mode=resolve_mode(route,actor);
    uint32_t graph=fc_get_u32(route+PC_ROUTE_GRAPH);
    uint32_t source=pc_route_node(graph,junction);
    Junction j={.route=route,.graph=graph,.junction=source,.mode=mode,.leader=FC_ROUTE_EXITS};
    uint32_t links=fc_get_u32(source+PC_NODE_LINKS);
    FcRouteExits exits=fc_route_exits(links,fc_get_u16(source+PC_NODE_TAIL));
    for (unsigned i=0;i<FC_ROUTE_EXITS;i++) j.scores[i]=score_exit(&j,i,exits.node[i]);
    FcRouteBallot ballot={&j,offer,break_tie,select_exit};
    fc_route_rank(&ballot);
#ifdef FC_TEST_JUNCTION
    fc_test_route_scores(j.scores);
#endif
#ifdef FC_TEST_ROUTE
    fc_test_route_pick(route,actor,junction,1);
#endif
    return j.leader==FC_ROUTE_EXITS?(uint32_t)FC_ROUTE_NO_SUCCESSOR:exits.node[j.leader];
}

/* The deltas wrap as signed halfwords before expansion into world units. */
static void prepare_tangent(uint32_t route,uint32_t end) {
    for (unsigned i=0;i<6;i+=2) {
        uint32_t delta=fc_get_u16(end+PC_NODE_X+i)-fc_get_u16(route+PC_ROUTE_X+i);
        delta-=fc_get_u16(route+PC_ROUTE_DX+i);
        fc_set_u16(route+PC_ROUTE_NEXT_DX+i,delta);
    }
    uint32_t vector=route+PC_ROUTE_NEXT_X;
    for (unsigned i=0;i<3;i++) fc_set_u32(vector+4*i,route_value(route+PC_ROUTE_NEXT_DX+2*i)<<8);
    uint32_t length=fc_vector_length(fc_game_pointer(vector));
    fc_set_u16(route+PC_ROUTE_NEXT_LENGTH,fc_shift_signed(length,8));
    uint32_t half=fc_shift_signed(length,1);
    fc_scale_point(fc_game_pointer(vector),half?0x80000000u/half:0,FC_SCALE_XYZ);
}

static int reversing(uint32_t route,uint32_t flags) {
    return (flags&FC_ROUTE_REVERSE) &&
           fc_get_u16(route+PC_ROUTE_NEXT)==fc_get_u16(route+PC_ROUTE_PREVIOUS);
}
static uint32_t prepare_facing(uint32_t route) {
    uint32_t flags=fc_get_u32(route+PC_ROUTE_FLAGS);
    uint32_t x=fc_get_u32(route+PC_ROUTE_NEXT_X),z=fc_get_u32(route+PC_ROUTE_NEXT_Z);
    if (!reversing(route,flags)) {
        uint32_t yaw=fc_get_u16(route+PC_ROUTE_NEXT_YAW);
        if (fc_get_u16(route+PC_ROUTE_YAW)!=yaw && !(flags&FC_ROUTE_LOCK_YAW))
            fc_set_u16(route+PC_ROUTE_YAW,yaw);
        uint32_t heading=fc_heading(z,x,pc_bearing_knots());
        fc_set_u16(route+PC_ROUTE_NEXT_YAW,fc_shift_signed(heading,12)&4095);
    }
    uint32_t horizontal=fc_distance_value(fc_distance2(x,z));
    uint32_t pitch=fc_heading(horizontal,fc_get_u32(route+PC_ROUTE_NEXT_Y),pc_bearing_knots());
    flags&=~(uint32_t)FC_ROUTE_TURN;
    fc_set_u16(route+PC_ROUTE_NEXT_PITCH,(0u-fc_shift_signed(pitch,12))&4095);
    fc_set_u32(route+PC_ROUTE_FLAGS,flags);
    if (flags&FC_ROUTE_ENABLE_BANK) {
        fc_set_u16(route+PC_ROUTE_BANK_AMOUNT,0);
        fc_set_u16(route+PC_ROUTE_BANK,0);
    }
    return flags;
}

static void install_facing(uint32_t route,uint32_t flags) {
    if (!(flags&FC_ROUTE_LOCK_PITCH)) {
        uint32_t pitch=fc_get_u16(route+PC_ROUTE_NEXT_PITCH),ignored;
        fc_set_u16(route+PC_ROUTE_START_PITCH,pitch);
        fc_set_u16(route+PC_ROUTE_PITCH,pitch);
        fc_sincos(pitch,pc_quarter_wave(),&ignored,fc_game_pointer(route+PC_ROUTE_DIRECTION_Y));
    }
    if (!(flags&FC_ROUTE_LOCK_YAW)) {
        uint32_t yaw=route_value(route+PC_ROUTE_NEXT_YAW);
        fc_set_u16(route+PC_ROUTE_START_YAW,yaw);
        fc_set_u16(route+PC_ROUTE_YAW,yaw);
        fc_sincos(yaw,pc_quarter_wave(),fc_game_pointer(route+PC_ROUTE_DIRECTION_X),
                  fc_game_pointer(route+PC_ROUTE_DIRECTION_Z));
    }
}

static void blend_tangents(uint32_t route) {
    uint32_t extent=route_value(route+PC_ROUTE_TURN_EXTENT)<<8;
    uint32_t incoming=fc_route_fraction(extent,route_value(route+PC_ROUTE_LENGTH)<<8);
    uint32_t outgoing=fc_route_fraction(extent,route_value(route+PC_ROUTE_NEXT_LENGTH)<<8);
    for (unsigned i=0;i<6;i+=2) {
        uint32_t end=fc_fixed_product(route_value(route+PC_ROUTE_NEXT_DX+i)<<8,outgoing);
        uint32_t start=fc_fixed_product(route_value(route+PC_ROUTE_DX+i)<<8,incoming);
        fc_set_u16(route+PC_ROUTE_BLEND+i,fc_shift_signed(end-start,10));
    }
    uint32_t flags=fc_get_u32(route+PC_ROUTE_FLAGS);
    fc_set_u32(route+PC_ROUTE_FLAGS,(flags&~(uint32_t)FC_ROUTE_DEPART)|FC_ROUTE_APPROACH);
}

static void prepare_turn(uint32_t route,uint32_t actor,uint32_t flags) {
    if (flags&FC_ROUTE_SNAP) return;
    if (reversing(route,flags)) {
        fc_set_u16(route+PC_ROUTE_YAW_CHANGE,0);
        fc_set_u16(route+PC_ROUTE_PITCH_CHANGE,0);
        return;
    }
    int16_t target=(int16_t)route_value(route+PC_ROUTE_NEXT_YAW);
    int16_t start=(int16_t)route_value(route+PC_ROUTE_START_YAW);
    FcRouteYaw yaw=fc_route_yaw(start,target);
    if (!yaw.change) fc_set_u16(route+PC_ROUTE_YAW_CHANGE,0);
    uint32_t pitch=0;
    if (!(flags&FC_ROUTE_LOCK_PITCH))
        pitch=(fc_get_u16(route+PC_ROUTE_NEXT_PITCH)-fc_get_u16(route+PC_ROUTE_START_PITCH))&4095;
    if (pitch>2048) pitch-=4096;
    fc_set_u16(route+PC_ROUTE_PITCH_CHANGE,pitch);
    if (!pitch && !yaw.change) return;
    int32_t current=(int32_t)route_value(route+PC_ROUTE_LENGTH);
    int32_t progress=(int32_t)fc_shift_signed(fc_get_u32(route+PC_ROUTE_PROGRESS),8);
    int32_t next=(int32_t)route_value(route+PC_ROUTE_NEXT_LENGTH);
    uint32_t extent=fc_route_turn(current,progress,next);
    fc_set_u16(route+PC_ROUTE_TURN_EXTENT,extent);
    fc_set_u16(route+PC_ROUTE_TURN_SCALE,extent?((0x80000000u/(extent<<7))>>10):32767);
    if (yaw.change) {
        fc_set_u16(route+PC_ROUTE_YAW_CHANGE,(uint32_t)yaw.change);
        if (flags&FC_ROUTE_ENABLE_BANK) {
            /* The raw angular difference sets lean, the corrected gap sets steering. */
            uint32_t bank=fc_route_bank(yaw.difference);
            uint32_t velocity=fc_get_u32(actor+PC_VEHICLE_SPEED);
            uint32_t speed=route_value(route+PC_ROUTE_SPEED);
            uint32_t ratio=fc_route_fraction(velocity,speed);
            if ((int32_t)ratio>65536) ratio=65536;
            fc_set_u16(route+PC_ROUTE_BANK,fc_fixed_product(ratio,bank<<16)>>16);
        }
    }
    blend_tangents(route);
}

void fc_plan_route_segment(uint32_t route,uint32_t actor,int approaching) {
#ifdef FC_TEST_ROUTE
    fc_test_route_plan(approaching);
#endif
    uint32_t junction=route_value(route+PC_ROUTE_CURRENT);
    uint32_t graph=fc_get_u32(route+PC_ROUTE_GRAPH);
    uint32_t next=choose_exit(route,actor,junction);
    fc_set_u16(route+PC_ROUTE_NEXT,next);
    if ((int16_t)next<0) return;
    prepare_tangent(route,pc_route_node(graph,(uint32_t)(int16_t)next));
    uint32_t flags=prepare_facing(route);
    if (approaching) prepare_turn(route,actor,flags);
    else install_facing(route,flags);
}

static uint32_t configure_route(uint32_t config,uint32_t route,uint32_t actor,uint32_t graph) {
    uint32_t index=first_node(graph,actor+PC_ACTOR_X);
    uint32_t first=pc_route_node(graph,(uint32_t)(int16_t)index);
    fc_set_u16(route+PC_ROUTE_OLDER,index);
    fc_set_u16(route+PC_ROUTE_PREVIOUS,index);
    for (unsigned i=0;i<6;i+=2) fc_set_u16(route+PC_ROUTE_X+i,fc_get_u16(first+PC_NODE_X+i));
    fc_set_u32(route+PC_ROUTE_PROGRESS,0);
    fc_set_u32(route+PC_ROUTE_TARGET,0);
    fc_set_u16(route+PC_ROUTE_SELECTOR,fc_get_u16(config+PC_ROUTE_CFG_SELECTOR));
    uint32_t flags=fc_get_u16(config+PC_ROUTE_CFG_FLAGS);
    fc_set_u32(route+PC_ROUTE_FLAGS,flags);
    flags|=(uint32_t)fc_get_u8(config+PC_ROUTE_CFG_MODE)<<24;
    fc_set_u32(route+PC_ROUTE_FLAGS,flags);
    uint32_t elevation=route_value(config+PC_ROUTE_CFG_HEIGHT);
    fc_set_u16(route+PC_ROUTE_HEIGHT,elevation);
    uint32_t offset=elevation<<4;
    if ((int32_t)offset>0 && (flags&FC_ROUTE_ASCEND)) offset=0;
    fc_set_u32(actor+PC_VEHICLE_SPEED,0);
    uint32_t speed=fc_shift_signed(fc_route_speed(route_value(config+PC_ROUTE_CFG_SPEED)),4);
    fc_set_u16(route+PC_ROUTE_TARGET_SPEED,speed);
    fc_set_u16(route+PC_ROUTE_SPEED,speed);
    fc_set_u16(route+PC_ROUTE_ACCEL,fc_route_speed(route_value(config+PC_ROUTE_CFG_ACCEL)));
    fc_set_u16(route+PC_ROUTE_DECEL,fc_route_speed(route_value(config+PC_ROUTE_CFG_DECEL)));
    fc_set_u16(route+PC_ROUTE_SPEED_FACTOR,fc_get_u16(config+PC_ROUTE_CFG_FACTOR));
    fc_set_u16(route+PC_ROUTE_DRAW_THRESHOLD,fc_get_u16(config+PC_ROUTE_CFG_THRESHOLD));
    fc_set_u16(route+PC_ROUTE_RANGE,fc_get_u16(config+PC_ROUTE_CFG_RANGE));
    fc_set_u16(route+PC_ROUTE_TIMER,0);
    fc_set_u16(route+PC_ROUTE_BANK_AMOUNT,0);
    fc_set_u16(route+PC_ROUTE_BANK,0);
    return offset;
}

static void initial_tangent(uint32_t route,uint32_t actor,uint32_t graph,uint32_t choice) {
    fc_set_u16(route+PC_ROUTE_CURRENT,choice);
    fc_set_u16(route+PC_ROUTE_NEXT,FC_ROUTE_PENDING);
    uint32_t node=(uint32_t)(int16_t)choice;
    if ((int32_t)node<0) fc_set_u32(route+PC_ROUTE_FLAGS,fc_get_u32(route+PC_ROUTE_FLAGS)|FC_ROUTE_STOP);
    /* A negative choice still uses the graph header for the initial pose. */
    uint32_t end=pc_route_node(graph,node);
    uint32_t vector=actor+PC_VEHICLE_DIRECTION_X;
    for (unsigned i=0;i<6;i+=2) {
        uint32_t delta=fc_get_u16(end+PC_NODE_X+i)-fc_get_u16(route+PC_ROUTE_X+i);
        fc_set_u16(route+PC_ROUTE_DX+i,delta);
    }
    for (unsigned i=0;i<3;i++) fc_set_u32(vector+4*i,route_value(route+PC_ROUTE_DX+2*i)<<8);
    uint32_t length=fc_vector_length(fc_game_pointer(vector));
    fc_set_u16(route+PC_ROUTE_LENGTH,fc_shift_signed(length,8));
    uint32_t factor=(int32_t)fc_magnitude32(length)>1 ? 0x80000000u/fc_shift_signed(length,1) : 0;
    fc_scale_point(fc_game_pointer(vector),factor,FC_SCALE_XYZ);
}

static void initial_facing(uint32_t route,uint32_t actor) {
    uint32_t x=fc_get_u32(actor+PC_VEHICLE_DIRECTION_X);
    uint32_t z=fc_get_u32(actor+PC_VEHICLE_DIRECTION_Z);
    uint32_t heading=fc_heading(z,x,pc_bearing_knots());
    uint32_t yaw=fc_shift_signed(heading,12)&4095;
    for (unsigned i=0;i<6;i+=2) fc_set_u16(route+PC_ROUTE_NEXT_YAW-i,yaw);
    fc_sincos(yaw,pc_quarter_wave(),fc_game_pointer(route+PC_ROUTE_DIRECTION_X),fc_game_pointer(route+PC_ROUTE_DIRECTION_Z));
    uint32_t horizontal=fc_distance_value(fc_distance2(x,z));
    uint32_t vertical=fc_get_u32(actor+PC_VEHICLE_DIRECTION_Y);
    uint32_t angle=fc_heading(horizontal,vertical,pc_bearing_knots());
    /* Spawn uses one's complement. Subsequent turns use ordinary negation. */
    uint32_t pitch=(~fc_shift_signed(angle,12))&4095;
    for (unsigned i=0;i<6;i+=2) fc_set_u16(route+PC_ROUTE_NEXT_PITCH-i,pitch);
}

void fc_start_route(uint32_t config,uint32_t route,uint32_t graph_entry,uint32_t actor) {
    if (!graph_entry) {
        fc_set_u32(route+PC_ROUTE_GRAPH,0);
        return;
    }
    fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|0x80000000u);
    uint32_t graph=fc_get_u32(graph_entry)+12;
    fc_set_u32(route+PC_ROUTE_GRAPH,graph);
    uint32_t offset=configure_route(config,route,actor,graph);
    uint32_t choice=choose_exit(route,actor,route_value(route+PC_ROUTE_PREVIOUS));
    initial_tangent(route,actor,graph,choice);
    initial_facing(route,actor);
    fc_set_u32(route+PC_ROUTE_DIRECTION_Y,fc_get_u32(actor+PC_VEHICLE_DIRECTION_Y));
    fc_set_u32(actor+PC_ACTOR_Y,(route_value(route+PC_ROUTE_Y)<<8)+offset);
}
