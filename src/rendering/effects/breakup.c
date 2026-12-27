#include "breakup.h"
#include "effect_request.h"
#include "native_cloud.h"
#include "native_fragment.h"
#include "native_generation.h"
#include "rewrite_effect_layout.h"
#include "gameplay/actors/actor_factory.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/physics/floor.h"
#include "math/native_geometry.h"
#include "math/native_rng.h"
#include "math/normal_table.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/rewrite_modelsvc_pose.h"
#include "resources/game_pool.h"

enum {
    FX_DURATION=22, FX_CHILD=101, FX_RADIAL=102, FX_DIRECTIONAL=106,
    FX_DIRECTION=112, FX_SPIN=118, FX_PIECE_FLAGS=123, FX_GRAVITY=124,
    FX_MODEL_STATE=128, FX_HEAD=132
};

int fc_fragment_base(uint32_t owner,const void *overrides,volatile uint32_t motion[3]) {
    const uint8_t *placement=overrides;
    if (!placement || !(placement[73]&2)) return 0;
    uint16_t policy=fc_get_u16(owner+PC_FX_POLICY);
    if (policy&FC_FRAGMENT_NO_MOTION) return 0;
    uint16_t magnitude;
    memcpy(&magnitude,placement+64,sizeof magnitude);
    int16_t scale=fc_fragment_scale(policy,magnitude);
    if (!scale) return 0;
    for (unsigned i=0;i<3;i++) {
        uint32_t value;
        memcpy(&value,placement+4+4*i,sizeof value);
        motion[i]=fc_effect_axis(value,scale).value;
    }
    return 1;
}

static uint16_t spin(uint32_t field,uint32_t span) {
    if (!span) return fc_get_u16(field+2);
    uint32_t draw=fc_random_primary();
    return fc_piece_fraction(draw,span)+fc_get_u16(field);
}

/* Both speed ranges take a draw only for a positive span. Radial
   motion starts at the upper bound, directed motion at the lower. */
static uint32_t speed(uint32_t field,int radial) {
    int16_t high=fc_get_u16(field+2),low=fc_get_u16(field);
    if (high<=low) return (uint32_t)high;
    uint32_t span=high-low;
    uint32_t draw=fc_random_primary();
    low=fc_get_u16(field);
    return low+(radial?span:0)+fc_piece_fraction(draw,span);
}

void fc_piece_speed(uint32_t owner,volatile uint32_t center[3],const volatile uint32_t *motion,
                    volatile uint16_t *pitch,volatile uint16_t *yaw,
                    volatile uint32_t *gravity,volatile uint32_t velocity[3]) {
    uint32_t field=owner+FX_SPIN;
    int16_t high=fc_get_u16(field+2),low=fc_get_u16(field);
    uint32_t span=high>low?high-low:0;
    *pitch=spin(field,span);
    *yaw=spin(field,span);
    uint32_t strength=1280+8*(fc_random_primary()&31);
    *gravity=strength;
    int8_t ratio=fc_get_u8(owner+FX_GRAVITY);
    *gravity=fc_piece_acceleration(strength*ratio)<<4;

    FcVector v={center[0],center[1],center[2]};
    if (fc_normalize(&v,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)))) {
        center[0]=v.x;
        center[1]=v.y;
        center[2]=v.z;
    }
    uint32_t radial=speed(owner+FX_RADIAL,1);
    for (unsigned i=0;i<3;i++) velocity[i]=fc_piece_rate(fc_asr32(center[i],4),radial);
    if (velocity[1]>>31) velocity[1]=0u-velocity[1];
    uint32_t directed=speed(owner+FX_DIRECTIONAL,0);
    if (directed) {
        for (unsigned i=0;i<3;i++) {
            int16_t axis=fc_get_u16(owner+FX_DIRECTION+2*i);
            velocity[i]+=fc_piece_rate(axis,directed);
        }
    }
    if (motion) for (unsigned i=0;i<3;i++) velocity[i]+=motion[i];
    if (fc_get_u8(owner+FX_PIECE_FLAGS)&4) velocity[1]=0;
}

/* Whole models use separate pitch and yaw rates and an independent
   countdown. A missing attachment marks the generator for release. */
static int launch_model(uint32_t owner,const void *overrides) {
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t source=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
    if (!source) {
        fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)|1);
        return 0;
    }
    uint32_t state=fc_pool_alloc(28,1);
    fc_set_u32(owner+FX_MODEL_STATE,state);
    if (!state) return 0;
    uint32_t strength=1280+8*(fc_random_primary()&31);
    fc_set_u32(state,strength);
    int8_t ratio=fc_get_u8(owner+FX_GRAVITY);
    fc_set_u32(state,(0u-fc_cloud_gravity(strength,ratio))<<4);
    uint32_t field=owner+FX_SPIN;
    int16_t high=fc_get_u16(field+2),low=fc_get_u16(field);
    uint32_t span=high>low?high-low:0;
    fc_set_u16(state+4,0);
    fc_set_u16(state+6,0);
    fc_set_u16(state+8,spin(field,span));
    fc_set_u16(state+10,spin(field,span));
    uint32_t directed=speed(owner+FX_DIRECTIONAL,0);
    for (unsigned i=0;i<3;i++) {
        int16_t axis=directed?fc_get_u16(owner+FX_DIRECTION+2*i):0;
        fc_set_u32(state+12+4*i,fc_piece_rate(axis,directed));
    }
    if (fc_get_u16(owner+PC_FX_POLICY)&0x104) {
        uint32_t *velocity=fc_game_pointer(state+12);
        fc_transform_points(fc_game_pointer(source+4),velocity,velocity,1);
    }
    uint32_t motion[3];
    if (fc_fragment_base(owner,overrides,motion)) {
        for (unsigned i=0;i<3;i++) {
            uint32_t component=state+12+4*i;
            fc_set_u32(component,fc_get_u32(component)+motion[i]);
        }
    }
    uint32_t definition=fc_get_u32(owner+PC_FX_DEFINITION);
    fc_set_u16(state+24,fc_get_u32(definition+32)?fc_get_u16(owner+FX_DURATION):0);
    uint8_t child=fc_get_u8(owner+FX_CHILD);
    fc_set_u16(owner+PC_FX_FINAL_TIMER,0);
    fc_set_u16(owner+FX_DURATION,0);
    fc_set_u32(owner+FX_HEAD,0);
    if (child) {
        unsigned bank=(fc_get_u8(owner+PC_FX_MODE)>>1)&1;
        fc_spawn_effect(fc_get_u32(owner+PC_FX_ATTACHMENT),0,child,NULL,bank);
    }
    return 1;
}

/* A class-4 actor borrows the component descriptors. Its motion array,
   copy of the model instance and 256-bit face selection belong to it. */
enum {
    SELECTOR=160, LIVE=161, COUNT=162, FLOOR=164, MASK=168, MOTION=200,
    ACTOR_BYTES=204, MAX_PIECES=12, VERTICES=4
};
_Static_assert(MASK+32==MOTION,"the face mask ends before the motion pointer");
_Static_assert(PC_PIECE_MOTION_BYTES==20,"nine signed halfwords and two byte rates");

static uint32_t piece_field(uint32_t piece,enum FcPieceLane lane) {
    return piece+(lane==FC_PIECE_YAW_RATE?19:2*lane);
}
static int16_t read_lane(uint32_t piece,enum FcPieceLane lane) {
    uint32_t field=piece_field(piece,lane);
    return lane>=FC_PIECE_PITCH_RATE?(int8_t)fc_get_u8(field):(int16_t)fc_get_u16(field);
}
static void write_lane(uint32_t piece,enum FcPieceLane lane,uint16_t value) {
    uint32_t field=piece_field(piece,lane);
    if (lane>=FC_PIECE_PITCH_RATE) fc_set_u8(field,value);
    else fc_set_u16(field,value);
}
static int16_t piece_floor(uint32_t actor) {
    return fc_get_u16(actor+FLOOR);
}
static const FcPieceFields fields={read_lane,write_lane,piece_floor};

static void reset_piece(uint32_t piece) {
    write_lane(piece,FC_PIECE_X,0);
    write_lane(piece,FC_PIECE_Y,0);
    write_lane(piece,FC_PIECE_Z,0);
    write_lane(piece,FC_PIECE_PITCH,0);
    write_lane(piece,FC_PIECE_YAW,0);
}
static void random_piece(uint32_t piece) {
    write_lane(piece,FC_PIECE_VX,fc_random_primary()&63);
    write_lane(piece,FC_PIECE_VY,256+(fc_random_primary()&255));
    uint32_t z=fc_random_primary()&63;
    write_lane(piece,FC_PIECE_GRAVITY,0xff00);
    write_lane(piece,FC_PIECE_VZ,z);
    write_lane(piece,FC_PIECE_PITCH_RATE,fc_random_primary());
    write_lane(piece,FC_PIECE_YAW_RATE,fc_random_primary());
}

/* The launch path uses a signed offset for both constant and indexed
   channels. Negative offsets are relative to the current frame. */
static uint32_t sample(uint32_t row,uint32_t channels,uint32_t frame,
                       uint8_t flags,FcModelComponent component) {
    int16_t field=fc_get_u16(row+pc_model_component_offset(component));
    if (flags&(32u>>component)) return (uint32_t)field;
    return (uint32_t)(int16_t)fc_get_u16(channels+2*(frame+field));
}

static void launch_piece(uint32_t owner,uint32_t piece,const uint32_t *motion,
                         uint32_t row,uint32_t channels,uint32_t frame,
                         uint32_t poses[MAX_PIECES+1][12]) {
    uint8_t slot=fc_get_u8(row+PC_MODEL_SLOT);
    uint8_t flags=fc_get_u8(row+PC_MODEL_SELECTORS);
    uint32_t local[12];
    uint32_t z=sample(row,channels,frame,flags,FC_MODEL_TURN_Z);
    uint32_t y=sample(row,channels,frame,flags,FC_MODEL_TURN_Y);
    uint32_t x=sample(row,channels,frame,flags,FC_MODEL_TURN_X);
    fc_rotate_axes(local,FC_ATTACHMENT_ROTATION,x,y,z,pc_quarter_wave());
    for (unsigned i=0;i<3;i++)
        local[9+i]=fc_model_displacement(sample(row,channels,frame,flags,FC_MODEL_MOVE_X+i));

    /* Slot zero normally holds identity. Guard custom data from indexing
       outside the hierarchy when a parent slot is missing. */
    if (!slot || slot>MAX_PIECES) slot=1;
    uint32_t *pose=poses[slot],*parent=poses[slot-1],center[3];
    fc_transform_points(parent,local,pose,4);
    for (unsigned i=0;i<3;i++) center[i]=pose[9+i]+=parent[9+i];

    uint16_t pitch,yaw;
    uint32_t gravity,velocity[3];
    fc_piece_speed(owner,center,motion,&pitch,&yaw,&gravity,velocity);
    write_lane(piece,FC_PIECE_VX,fc_piece_from_world(velocity[0]));
    write_lane(piece,FC_PIECE_GRAVITY,fc_piece_from_world(gravity));
    write_lane(piece,FC_PIECE_VY,fc_piece_from_world(velocity[1]));
    write_lane(piece,FC_PIECE_VZ,fc_piece_from_world(velocity[2]));
    /* Both axes use the first spin. The second draw is still required. */
    uint32_t rate=fc_piece_from_world((int16_t)pitch);
    write_lane(piece,FC_PIECE_PITCH_RATE,rate);
    write_lane(piece,FC_PIECE_YAW_RATE,rate);
}

static uint32_t first_component(uint32_t row,uint8_t vertex) {
    for (unsigned i=0;i<MAX_PIECES;i++,row+=PC_MODEL_DESCRIPTOR_BYTES) {
        uint32_t offset=vertex-fc_get_u8(row+PC_MODEL_POINT_START);
        if (offset<fc_get_u8(row+PC_MODEL_POINT_COUNT)) return row;
        if (fc_model_last_part(fc_get_u8(row+PC_MODEL_SELECTORS))) break;
    }
    return 0;
}

static int contained(uint32_t command,uint32_t row) {
    if (!row) return 0;
    uint32_t first=fc_get_u8(row+PC_MODEL_POINT_START);
    uint32_t last=first+fc_get_u8(row+PC_MODEL_POINT_COUNT)-1;
    for (unsigned i=0;i<3;i++)
        if (!fc_piece_contains(fc_get_u8(command+VERTICES+i),first,last)) return 0;
    return fc_model_command(fc_get_u32(command)).shape!=FC_MODEL_QUAD ||
           fc_piece_contains(fc_get_u8(command+VERTICES+3),first,last);
}

/* Selection bits count backwards from one. At birth, keep faces
   contained within a single part. Each landing intersects the current
   mask with that part's faces, even when several land in one tick. */
static void select_faces(uint32_t actor,uint32_t model,uint32_t landed) {
    if (!landed) memset(fc_game_pointer(actor+MASK),0,32);
    uint32_t list=fc_get_u32(model+PC_MODEL_LINKS);
    uint32_t command=list+4;
    for (uint32_t count=fc_get_u32(list);(int32_t)count>0;--count,command+=MODEL_COMMAND_BYTES) {
        FcModelPiece bit=fc_model_piece(count);
        if (bit.word>=8) continue; /* bit zero is unused, leaving 255 faces */
        uint32_t field=actor+MASK+4*bit.word;
        if (landed) {
            uint32_t current=fc_get_u32(field);
            if ((current&bit.mask) && !contained(command,landed)) fc_set_u32(field,current&~bit.mask);
        } else {
            uint8_t vertex=fc_get_u8(command+VERTICES);
            uint32_t row=first_component(fc_get_u32(model+PC_MODEL_HIERARCHY),vertex);
            if (contained(command,row)) fc_set_u32(field,fc_get_u32(field)|bit.mask);
        }
    }
}

static void copy_owner(uint32_t actor,uint32_t source,uint8_t selector) {
    for (unsigned i=0;i<76;i+=4)
        fc_set_u32(actor+PC_ACTOR_MODEL+i,fc_get_u32(source+PC_ACTOR_MODEL+i));
    fc_set_u8(actor+PC_ACTOR_BANDS,0);
    fc_set_u8(actor+SELECTOR,selector);
    fc_set_u8(actor+PC_ACTOR_CHANNEL,0);
    fc_set_u8(actor+PC_ACTOR_CHANNEL_HANDLE,255);
    fc_set_u8(actor+PC_ACTOR_BYTE_35,0);
    fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(source+PC_ACTOR_FLAGS));
    uint32_t draw=actor+PC_ACTOR_MODEL+PC_SHAPE_DRAW_FLAGS;
    fc_set_u8(draw,fc_get_u8(draw)&~16);
    uint16_t number=fc_get_u16(source+PC_ACTOR_NUMBER)|0x800;
    fc_set_u8(actor+PC_ACTOR_CLASS,FC_CLASS_BREAKUP);
    fc_set_u16(actor+PC_ACTOR_NUMBER,number);
    fc_set_u8(actor+PC_ACTOR_ROUTE_FIRST,fc_get_u8(source+PC_ACTOR_ROUTE_FIRST));
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
    fc_set_u8(actor+PC_ACTOR_ROUTE_SECOND,fc_get_u8(source+PC_ACTOR_ROUTE_SECOND));
    fc_set_u32(actor+PC_ACTOR_FLAGS,(flags&0xffbfdfffu)|0x120001d);
    for (unsigned i=0;i<3;i++) fc_set_u32(actor+PC_ACTOR_HIT_SCRIPT+4*i,0);
    fc_set_u32(actor+132,0);
    for (unsigned i=0;i<4;i++) fc_set_u8(actor+PC_ACTOR_INBOX+2*i,0);
}

static void initialize(uint32_t actor,const FcActorRequest *request) {
    uint32_t motion=fc_pool_alloc(MAX_PIECES*PC_PIECE_MOTION_BYTES,3);
    fc_set_u32(actor+MOTION,motion);
    const FcBreakupStart *start=request->breakup;
    copy_owner(actor,start->source,start->selector);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t row=fc_get_u32(model+PC_MODEL_HIERARCHY);
    uint32_t poses[MAX_PIECES+1][12]={{0}},base[3],frame=0,channels=0;
    int inherit=0;
    if (start->owner) {
        memcpy(poses[0],fc_game_pointer(PC_MODEL_IDENTITY),PC_MATRIX_BYTES);
        frame=(uint32_t)(int16_t)fc_get_u16(actor+PC_ACTOR_MODEL+PC_SHAPE_FRAME);
        channels=fc_get_u32(model+PC_MODEL_POSE_CHANNELS);
        inherit=fc_fragment_base(start->owner,start->overrides,base);
    }
    unsigned count=0;
    while (motion && count<MAX_PIECES) {
        uint32_t piece=motion+count*PC_PIECE_MOTION_BYTES;
        reset_piece(piece);
        if (start->owner)
            launch_piece(start->owner,piece,inherit?base:NULL,row,channels,frame,poses);
        else random_piece(piece);
        ++count;
        if (fc_model_last_part(fc_get_u8(row+PC_MODEL_SELECTORS))) break;
        row+=PC_MODEL_DESCRIPTOR_BYTES;
    }
    uint32_t center=actor+PC_ACTOR_BOUND_CENTER;
    uint32_t floor=fc_floor_height(fc_game_pointer(center),NULL,NULL,NULL);
    uint32_t relative=floor-fc_get_u32(center+4);
    fc_set_u16(actor+FLOOR,fc_asr32(relative,3));
    fc_set_u8(actor+COUNT,count);
    fc_set_u8(actor+LIVE,count);
    select_faces(actor,model,0);
}

static void advance(uint32_t actor,uint32_t elapsed) {
    uint32_t motion=fc_get_u32(actor+MOTION);
    for (int i=0;i<(int8_t)fc_get_u8(actor+COUNT);i++,motion+=PC_PIECE_MOTION_BYTES) {
        FcPieceStep step=fc_piece_step(&fields,actor,motion,elapsed);
        if (step.state!=FC_PIECE_LANDED) continue;
        fc_set_u8(actor+LIVE,fc_get_u8(actor+LIVE)-1);
        uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
        uint32_t row=fc_get_u32(model+PC_MODEL_HIERARCHY)+PC_MODEL_DESCRIPTOR_BYTES*i;
        select_faces(actor,model,row);
    }
    if ((int8_t)fc_get_u8(actor+LIVE)<=0) fc_retire_actor(actor);
}

static void draw(uint32_t actor) {
    uint8_t first=fc_get_u8(actor+PC_ACTOR_ROUTE_FIRST);
    uint8_t second=fc_get_u8(actor+PC_ACTOR_ROUTE_SECOND);
    if (first || second) fc_set_model_uv(first,second);
    uint32_t motion=fc_get_u32(actor+MOTION);
    uint8_t selector=fc_get_u8(actor+SELECTOR);
    fc_draw_model_pieces(actor+PC_ACTOR_MODEL,selector,motion,actor+MASK);
    if (fc_get_u8(actor+PC_ACTOR_ROUTE_FIRST) || fc_get_u8(actor+PC_ACTOR_ROUTE_SECOND))
        fc_set_model_uv(0,0);
}

uint32_t fc_model_breakup_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return ACTOR_BYTES;
    case FC_ACTOR_INIT_METHOD: initialize(actor,message.request); break;
    case FC_ACTOR_DRAW_METHOD: draw(actor); break;
    case FC_ACTOR_RELEASE_METHOD: {
        uint32_t motion=fc_get_u32(actor+MOTION);
        if (motion) fc_pool_free(motion);
        break;
    }
    case FC_ACTOR_TICK_METHOD: advance(actor,message.argument); break;
    case 16: return 1;
    }
    return 0;
}

static int separate_parts(uint32_t owner,const void *overrides,uint32_t link,uint32_t source) {
    if (!source) return 0;
    uint32_t model=fc_get_u32(source);
    if (!fc_model_fixed_frame(fc_get_u32(model+PC_MODEL_FEATURES))) return 0;
    if (fc_get_u8(link+PC_FX_LINK_KIND)) return 0;
    fc_set_u32(owner+FX_HEAD,0);
    uint32_t actor=fc_get_u32(link+PC_FX_LINK_OWNER);
    for (unsigned i=0;i<9;i++)
        fc_set_u32(actor+PC_ACTOR_BASIS+4*i,fc_get_u32(PC_MODEL_IDENTITY+4*i));
    link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    FcBreakupStart start={fc_get_u32(link+PC_FX_LINK_OWNER),owner,overrides,255};
    FcActorRequest request={.target=FC_ACTOR_BREAKUP,.breakup=&start};
    fc_create_local_actor(&request);
    if (!fc_get_u16(owner+FX_DURATION)) {
        fc_set_u16(owner+PC_FX_FINAL_TIMER,FC_FRAGMENT_DEFAULT_TICKS);
        fc_set_u16(owner+FX_DURATION,FC_FRAGMENT_DEFAULT_TICKS);
    }
    return 1;
}

int fc_start_fragments(uint32_t owner,const void *overrides) {
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t source=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
    uint8_t flags=fc_get_u8(owner+FX_PIECE_FLAGS);
    enum FcFragmentPath path=fc_fragment_path(flags);
    if (path==FC_FRAGMENT_WHOLE) return launch_model(owner,overrides);
    if (path==FC_FRAGMENT_COMPONENTS) {
        if (separate_parts(owner,overrides,link,source)) return 1;
        fc_set_u8(owner+FX_PIECE_FLAGS,flags&~(FC_FRAGMENT_MODEL|FC_FRAGMENT_BREAKUP));
    }
    return fc_emit_fragments(owner,overrides);
}
