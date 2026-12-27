/* Projectile construction and its fixed-point launch geometry. */
#include "projectile_launch.h"
#include "native_field.h"
#include "native_projectile.h"
#include "rewrite_dispatch_layout.h"
#include "rewrite_field_layout.h"
#include "gameplay/actors/actor_factory.h"
#include "gameplay/actors/native_attachment.h"
#include "gameplay/actors/rewrite_linkstate.h"
#include "gameplay/player/player_state.h"
#include "math/native_geometry.h"
#include "math/native_math.h"
#include "math/native_rng.h"
#include "math/normal_table.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/models/animation.h"
#include "rendering/models/native_packed.h"
#include "rendering/view/camera.h"
#include "rendering/view/rewrite_view_layout.h"

static const volatile uint16_t *normal_table(void) {
    return fc_game_pointer(fc_get_u32(PC_NORM_TABLE));
}

void fc_high_arc(uint32_t speed,volatile uint32_t out[3],const volatile uint32_t origin[3],
                 const volatile uint32_t target[3],uint32_t gravity) {
    uint32_t planar[2]={target[0]-origin[0],target[2]-origin[2]};
    uint32_t distance=fc_planar(planar);
    if ((int32_t)distance<2) distance=2;
    uint32_t height=target[1]-origin[1];
    speed*=FC_FIELD_HZ;
    FcArc arc=fc_attachment_arc(speed,gravity,distance,height);
    uint32_t delta=(0x4000u-arc.product)<<2;
    uint32_t root=delta>>31?0:fc_root_q16(delta);
    uint32_t twice=arc.coefficient<<1;
    int positive=(int32_t)twice>0;
    uint32_t divisor=fc_shift_signed(positive?twice:0u-twice,1);
    uint32_t scale=divisor?0x80000000u/divisor:0;
    uint32_t tangent=fc_fixed_product(scale,root+65536);
    uint32_t angle=fc_heading(65536,positive?tangent:0u-tangent,pc_bearing_knots());
    uint32_t sine,cosine;
    fc_sincos(fc_shift_signed(angle,12),pc_quarter_wave(),&sine,&cosine);
    if (cosine>>31) cosine=0u-cosine;
    uint32_t rate=fc_shift_signed(speed,2);
    uint32_t horizontal=fc_shift_signed(cosine,2)*rate;
    fc_scale_point(planar,fc_shift_signed(horizontal,12),FC_SCALE_XY);
    out[0]=planar[0];
    out[1]=fc_shift_signed(fc_shift_signed(sine,2)*rate,12);
    out[2]=planar[1];
}

/* Even a faster target advances once. Predict at most nine steps and
   subtract half a step before normalizing the intercept direction. */
void fc_lead_point(const volatile uint32_t origin[3],volatile uint32_t out[3],
                   uint32_t speed,uint32_t reach,const volatile uint32_t target[3],
                   const volatile uint32_t direction[3],uint32_t motion) {
    unsigned remaining=(int32_t)(motion<<4)<(int32_t)speed?1:9;
    uint32_t step[3],point[3];
    for (unsigned i=0;i<3;i++) step[i]=fc_attachment_lead(direction[i],motion);
    for (unsigned i=0;i<3;i++) point[i]=target[i];
    uint32_t covered=0;
    do {
        covered+=speed<<6;
        for (unsigned i=0;i<3;i++) point[i]+=step[i];
    } while ((int32_t)fc_separation(point,origin)>(int32_t)covered &&
             (int32_t)covered<(int32_t)reach && --remaining);
    for (unsigned i=0;i<3;i++) point[i]-=origin[i]+fc_shift_signed(step[i],1);
    FcVector v={point[0],point[1],point[2]};
    fc_normalize(&v,normal_table());
    out[0]=v.x;
    out[1]=v.y;
    out[2]=v.z;
}

/* The direction of a guided shot remains borrowed until its model,
   animation and initial spin have been chosen. Shells and mines carry
   their full initial velocity instead. */
typedef struct FcProjectileStart {
    uint32_t model,owner,target,gravity,blast;
    uint8_t bands,channel,subtype,effect;
    union {
        struct {
            const volatile uint32_t *direction;
            uint32_t speed,reach,options;
            uint16_t rate,acceleration,operand;
            uint8_t selector;
        } shot;
        struct {
            uint32_t velocity[3],timer,mode;
            uint16_t radius;
        } field;
    };
} FcProjectileStart;

static FcActorRequest projectile(uint8_t kind,uint32_t owner,uint32_t flags,
                                 const FcProjectileStart *start) {
    uint32_t number=fc_get_u16(owner+PC_ACTOR_NUMBER);
    uint8_t source_class=fc_get_u8(owner+PC_ACTOR_CLASS);
    return (FcActorRequest){
        .target=fc_constructed_handler(kind),.projectile=start,
        .seed={
            .number=fc_projectile_number(number,source_class),.kind=kind,
            .group=fc_get_u8(owner+PC_ACTOR_GROUP),.team=fc_get_u8(owner+PC_ACTOR_TEAM),
            .flags=fc_field_flags(flags,fc_get_u32(owner+PC_ACTOR_FLAGS)),
            .health=kind==FC_CLASS_MINE?20000:40
        }
    };
}

static void copy_point(uint32_t dest[3],const volatile uint32_t point[3]) {
    for (unsigned i=0;i<3;i++) dest[i]=point[i];
}

static uint32_t world_units(uint16_t value) {
    return (uint32_t)(int16_t)value<<4;
}

FcShotSpec fc_shot_spec(uint32_t amount) {
    return (FcShotSpec){
        .amount=fc_get_u16(amount),
        .spread=fc_get_u16(pc_shot_field(amount,PC_SHOT_SPREAD)),
        .rate=fc_get_u16(pc_shot_field(amount,PC_SHOT_PREDICTION_RATE)),
        .acceleration=fc_get_u16(pc_shot_field(amount,PC_SHOT_ACCELERATION)),
        .reach=fc_get_u16(pc_shot_field(amount,PC_SHOT_REACH)),
        .bands=fc_get_u8(pc_shot_field(amount,PC_SHOT_BANDS)),
        .channel=fc_get_u8(pc_shot_field(amount,PC_SHOT_CHANNEL))
    };
}

uint32_t fc_launch_shot(const FcShotLaunch *launch) {
    FcShotSpec spec=launch->spec;
    FcProjectileStart start={
        .model=launch->model,.owner=launch->source,.target=launch->target,
        .bands=spec.bands,.channel=spec.channel,.blast=world_units(spec.spread),
        .subtype=launch->subtype,.effect=launch->effect,
        .shot={
            .direction=launch->direction,.options=launch->options,
            .rate=spec.rate,.acceleration=spec.acceleration,
            .speed=fc_shot_initial_speed((int16_t)spec.rate,spec.acceleration),
            .reach=world_units(spec.reach),.selector=launch->selector,.operand=launch->operand
        }
    };
    FcActorRequest request=projectile(FC_CLASS_SHOT,launch->source,launch->flags,&start);
    request.seed.damage=spec.amount;
    copy_point(request.seed.position,launch->position);
    return fc_create_local_actor(&request);
}

static FcActorRequest field_request(uint8_t kind,const FcFieldLaunch *launch,FcProjectileStart *start) {
    uint32_t amount=launch->amount;
    FcActorRequest request=projectile(kind,launch->source,launch->flags,start);
    request.seed.damage=fc_get_u16(amount);
    start->model=fc_get_u32(fc_get_u32(launch->slot));
    start->owner=launch->source;
    start->gravity=world_units(fc_get_u16(pc_shot_field(amount,PC_SHOT_REACH)));
    start->blast=world_units(fc_get_u16(pc_shot_field(amount,PC_SHOT_SPREAD)));
    start->bands=fc_get_u8(pc_shot_field(amount,PC_SHOT_BANDS));
    start->channel=fc_get_u8(pc_shot_field(amount,PC_SHOT_CHANNEL));
    if (kind==FC_CLASS_MINE) request.seed.channel=start->channel;
    return request;
}

uint32_t fc_launch_split(const FcFieldLaunch *launch,uint32_t target,
                         const volatile uint32_t point[3],uint8_t subtype,uint8_t effect) {
    FcProjectileStart start={.target=target,.subtype=subtype,.effect=effect};
    FcActorRequest request=field_request(FC_CLASS_SPLIT,launch,&start);
    if (point) {
        /* A lobbed shell raises the live firing point before solving
           its arc. A stationary timed charge has no split behavior. */
        uint32_t boxes=fc_get_u32(start.model+PC_MODEL_CONTACT_BOXES);
        launch->position[1]+=world_units(fc_get_u16(boxes+PC_BOX_FIRST+PC_BOX_VOLUME_RADIUS));
    }
    copy_point(request.seed.position,launch->position);
    if (point) {
        uint32_t rate=world_units(fc_get_u16(pc_shot_field(launch->amount,PC_SHOT_PREDICTION_RATE)));
        fc_high_arc(rate,start.field.velocity,launch->position,point,start.gravity);
    }
    return fc_create_local_actor(&request);
}

uint32_t fc_launch_debris(uint32_t model,const volatile uint32_t point[3],uint32_t actor) {
    FcProjectileStart start={.model=model,.owner=actor,.gravity=0xa000};
    FcActorRequest request=projectile(FC_CLASS_SPLIT,actor,9,&start);
    request.seed.flags=9;
    request.seed.health=1;
    copy_point(request.seed.position,point);
    /* The launch uses the player's camera. Actor initialization sees
       the previous camera again, including during any nested effects. */
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t previous=fc_get_u32(PC_VIEW);
    fc_select_camera(fc_player_camera_id(player));
    uint32_t camera=fc_get_u32(PC_VIEW);
    uint32_t speed=224+(fc_random_primary()&15);
    fc_high_arc(speed,start.field.velocity,point,fc_game_pointer(camera),start.gravity);
    fc_set_u32(PC_VIEW,previous);
    return fc_create_local_actor(&request);
}

uint32_t fc_launch_mine(const FcFieldLaunch *launch,const volatile uint32_t velocity[3],int absolute) {
    FcProjectileStart start={0};
    FcActorRequest request=field_request(FC_CLASS_MINE,launch,&start);
    int16_t lifetime=(int16_t)fc_get_u16(pc_shot_field(launch->amount,PC_SHOT_MINE_LIFETIME));
    start.field.mode=start.channel;
    start.field.timer=fc_mine_initial_countdown(fc_random_primary(),lifetime);
    copy_point(request.seed.position,launch->position);
    uint32_t speed=absolute?0:fc_get_u32(launch->source+PC_MOTION_SPEED);
    if (speed) velocity=fc_game_pointer(launch->source+PC_MOTION_DIRECTION);
    if (velocity) copy_point(start.field.velocity,velocity);
    if (!absolute) {
        uint32_t rate=speed?speed<<8:
            (uint32_t)(int16_t)fc_get_u16(pc_shot_field(launch->amount,PC_SHOT_PREDICTION_RATE));
        fc_scale_point(start.field.velocity,rate,FC_SCALE_XYZ);
    }
    return fc_create_local_actor(&request);
}

/* Burst mines use a fixed gravity, an explicit search radius and the
   authored timer. Only ordinary mine drops consume a jitter draw. */
uint32_t fc_launch_burst(const FcFieldLaunch *launch) {
    FcProjectileStart start={0};
    FcActorRequest request=field_request(FC_CLASS_MINE,launch,&start);
    request.seed.health=1000;
    start.gravity=65536;
    start.field.mode=UINT32_MAX;
    start.field.timer=(int16_t)fc_get_u16(pc_shot_field(launch->amount,PC_SHOT_MINE_LIFETIME));
    start.field.radius=fc_get_u16(pc_shot_field(launch->amount,PC_SHOT_MINE_RADIUS));
    copy_point(request.seed.position,launch->position);
    return fc_create_local_actor(&request);
}

static void place_center(uint32_t actor) {
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    if (!model) return;
    uint32_t boxes=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
    uint32_t frame=(int16_t)fc_get_u16(actor+PC_FLIGHT_FRAME);
    fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),
                   fc_game_pointer(pc_contact_boxes(boxes,frame)),
                   fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
}

static void bind_source(uint32_t actor,uint32_t source) {
    fc_set_u32(actor+PC_IMPACT_SOURCE,source);
    if (!source) return;
    uint32_t id=fc_get_u32(source+PC_ACTOR_ID);
    fc_set_u32(actor+PC_IMPACT_SOURCE_ID,id);
    if ((int32_t)id<=0) fc_set_u32(actor+PC_IMPACT_SOURCE,0);
}

static void shot_origin(uint32_t actor,uint32_t draw) {
    /* Range uses a quantized origin. Collision and the first motion
       step each keep a full-precision copy of the position. */
    fc_set_u16(actor+PC_FLIGHT_SPIN,draw&4095);
    for (unsigned i=0;i<3;i++) {
        uint32_t value=fc_get_u32(actor+PC_ACTOR_X+4*i);
        fc_set_u16(actor+PC_FLIGHT_SPAWN_X+2*i,value>>8);
        fc_set_u32(actor+PC_FLIGHT_PREVIOUS+4*i,value);
        fc_set_u32(actor+PC_ACTOR_BOUND_CENTER+4*i,value);
    }
}

void fc_initialize_shot(uint32_t actor,const FcActorRequest *request) {
    const FcProjectileStart *start=request->projectile;
    fc_initialize_local_actor(actor,request);
    fc_initialize_model(actor+PC_ACTOR_MODEL,start->model,0);
    fc_set_u8(actor+PC_FLIGHT_SUBTYPE,start->subtype);
    fc_set_u8(actor+PC_FLIGHT_SELECTOR,start->shot.selector);
    fc_set_u16(actor+PC_FLIGHT_OPERAND,start->shot.operand);
    fc_set_u8(actor+PC_ACTOR_BANDS,start->bands);
    fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|0x40000);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t clips=model?fc_get_u32(model+PC_FLIGHT_MODEL_ANIM):0;
    if (clips) fc_clip_initialize(clips,actor+PC_FLIGHT_ANIM,1,0);
    fc_set_u32(actor+PC_FLIGHT_MODE,start->target!=0);
    fc_set_u8(actor+PC_FLIGHT_CHILD_EFFECT,start->effect);
    shot_origin(actor,fc_random_primary());
    fc_set_u32(actor+PC_FLIGHT_SPEED,start->shot.speed);
    uint8_t type=fc_get_u8(actor+PC_FLIGHT_SUBTYPE);
    fc_set_u16(actor+PC_FLIGHT_NOMINAL,start->shot.rate);
    fc_set_u16(actor+PC_FLIGHT_ACCELERATION,start->shot.acceleration);
    fc_set_u32(actor+PC_FLIGHT_BANK,0);
    fc_set_u32(actor+PC_FLIGHT_BANK+4,65536);
    fc_set_u32(actor+PC_FLIGHT_BANK+8,0);
    if (type==FC_PROJECTILE_FIELD) fc_set_u16(actor+PC_ACTOR_HEALTH,2*request->seed.damage);
    fc_set_u16(actor+PC_ACTOR_CONTACT_DAMAGE,request->seed.damage);
    fc_set_u8(actor+PC_ACTOR_CHANNEL,start->channel);
    fc_set_u32(actor+PC_FLIGHT_TARGET,start->target);
    fc_set_u32(actor+PC_FLIGHT_OPTIONS,start->shot.options);
    if (start->target) {
        uint32_t id=fc_get_u32(start->target+PC_ACTOR_ID);
        fc_set_u32(actor+PC_FLIGHT_TARGET_ID,id);
        if ((int32_t)id<=0) fc_set_u32(actor+PC_FLIGHT_TARGET,0);
    }
    if (fc_get_u32(actor+PC_FLIGHT_TARGET) && type==19 &&
        fc_get_u32(actor+PC_FLIGHT_MODE)==FC_GUIDANCE_TRACK)
        fc_set_u32(actor+PC_FLIGHT_MODE,FC_GUIDANCE_RISE);
    bind_source(actor,start->owner);
    fc_set_u16(actor+PC_FLIGHT_RANGE,start->shot.reach>>8);
    for (unsigned i=0;i<3;i++)
        fc_set_u32(actor+PC_FLIGHT_DIRECTION+4*i,start->shot.direction[i]);
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
    fc_set_u16(actor+PC_FLIGHT_BLAST,fc_shift_signed(start->blast,8));
    fc_set_u16(actor+PC_FLIGHT_TIMER,FC_FLIGHT_GUIDANCE_TICKS);
    fc_set_u32(actor+PC_ACTOR_FLAGS,(flags&~8192u)|0x800002);
    fc_orientation(FC_FORWARD,fc_game_pointer(actor+PC_FLIGHT_DIRECTION),NULL,
                   fc_game_pointer(actor+PC_ACTOR_BASIS),normal_table());
    place_center(actor);
}

static const FcProjectileStart *bind_field(uint32_t actor,const FcActorRequest *request) {
    const FcProjectileStart *start=request->projectile;
    fc_initialize_local_actor(actor,request);
    fc_set_u8(actor+PC_ACTOR_BANDS,start->bands);
    for (unsigned i=0;i<3;i++)
        fc_set_u32(actor+PC_ACTOR_X+4*i,request->seed.position[i]);
    fc_initialize_model(actor+PC_ACTOR_MODEL,start->model,0);
    return start;
}

void fc_initialize_split(uint32_t actor,const FcActorRequest *request) {
    const FcProjectileStart *start=bind_field(actor,request);
    fc_set_u8(actor+PC_SPLIT_EFFECT,start->effect);
    fc_set_u8(actor+PC_SPLIT_SUBTYPE,start->subtype);
    if (start->subtype==FC_SPLIT_PARENT)
        fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|0x200000);
    fc_set_u16(actor+PC_ACTOR_HEALTH,request->seed.health);
    fc_set_u16(actor+PC_ACTOR_CONTACT_DAMAGE,request->seed.damage);
    fc_set_u32(actor+PC_SPLIT_GRAVITY,start->gravity);
    fc_set_u32(actor+PC_SPLIT_BLAST_RADIUS,start->blast);
    fc_set_u8(actor+PC_ACTOR_CHANNEL,start->channel);
    fc_set_u32(actor+PC_SPLIT_TARGET,start->target);
    fc_set_u32(actor+PC_SPLIT_SOURCE,start->owner);
    fc_set_u32(actor+PC_SPLIT_SOURCE_ID,fc_get_u32(start->owner+PC_ACTOR_ID));
    for (unsigned i=0;i<12;i+=4)
        fc_set_u32(actor+PC_SPLIT_SOURCE_CENTER+i,fc_get_u32(start->owner+PC_ACTOR_BOUND_CENTER+i));
    for (unsigned i=0;i<3;i++)
        fc_set_u32(actor+PC_FIELD_VX+4*i,start->field.velocity[i]);
    uint32_t target=fc_get_u32(actor+PC_SPLIT_TARGET);
    fc_set_u32(actor+PC_SPLIT_TARGET_ID,target?fc_get_u32(target+PC_ACTOR_ID):0);
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
    fc_set_u32(actor+PC_ACTOR_FLAGS,(flags&~8192u)|0x840002);
    place_center(actor);
}

void fc_initialize_mine(uint32_t actor,const FcActorRequest *request) {
    const FcProjectileStart *start=bind_field(actor,request);
    fc_set_u16(actor+PC_ACTOR_HEALTH,request->seed.health);
    fc_set_u16(actor+PC_ACTOR_CONTACT_DAMAGE,request->seed.damage);
    fc_set_u32(actor+PC_MINE_GRAVITY,start->gravity);
    fc_set_u32(actor+PC_MINE_BLAST_RADIUS,start->blast);
    fc_set_u32(actor+PC_MINE_MODE,start->field.mode);
    fc_set_u32(actor+PC_MINE_REMAINING,start->field.timer);
    fc_set_u8(actor+PC_ACTOR_CHANNEL,start->channel);
    fc_set_u16(actor+PC_MINE_RADIUS,start->field.radius);
    bind_source(actor,start->owner);
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
    fc_set_u8(actor+PC_MINE_STATE,0);
    fc_set_u32(actor+PC_ACTOR_FLAGS,(flags&~8192u)|0x840002);
    for (unsigned i=0;i<3;i++)
        fc_set_u32(actor+PC_FIELD_VX+4*i,start->field.velocity[i]);
    FcVector v={start->field.velocity[0],start->field.velocity[1],start->field.velocity[2]};
    if (v.x || v.y || v.z) fc_normalize(&v,normal_table());
    else v.z=65536;
    fc_set_u32(actor+PC_MOTION_DIRECTION,v.x);
    fc_set_u32(actor+PC_MOTION_DIRECTION+4,v.y);
    fc_set_u32(actor+PC_MOTION_DIRECTION+8,v.z);
    fc_orientation(FC_FORWARD,fc_game_pointer(actor+PC_MOTION_DIRECTION),NULL,
                   fc_game_pointer(actor+PC_ACTOR_BASIS),normal_table());
    place_center(actor);
}
