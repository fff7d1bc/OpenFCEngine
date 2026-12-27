/* Shared actor initialization and the children created during play. */
#include "actor_factory.h"
#include "actor_lifecycle.h"
#include "native_actorsvc.h"
#include "native_gameevents.h"
#include "native_hinge.h"
#include "native_linkstate.h"
#include "rewrite_component_layout.h"
#include "rewrite_linkstate.h"
#include "rewrite_part_layout.h"
#include "rewrite_patrol_layout.h"
#include "rewrite_props.h"
#include "gameplay/physics/floor.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "math/native_geometry.h"
#include "math/normal_table.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/effects/actor_effects.h"
#include "rendering/models/animation.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/native_packed.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/view/rewrite_view_layout.h"

static void bind_descriptor(uint32_t actor,uint32_t definition,uint32_t hooks,
                            const FcActorSeed *seed) {
    if (hooks) {
        for (unsigned i=0;i<3;i++)
            fc_set_u32(actor+PC_ACTOR_HIT_SCRIPT+4*i,fc_get_u32(hooks+0x24+4*i));
    } else {
        fc_set_u32(actor+PC_ACTOR_RETIRE_SCRIPT,0);
        fc_set_u32(actor+PC_ACTOR_HIT_SCRIPT,0);
        fc_set_u32(actor+PC_ACTOR_EVENT_SCRIPT,0);
    }
    /* A live descriptor can alias the destination. Read each field as
       it is applied. Only local children have copied values. */
    fc_set_u8(actor+PC_ACTOR_ROUTE_FIRST,seed?seed->first:fc_get_u8(definition+34));
    fc_set_u8(actor+PC_ACTOR_ROUTE_SECOND,seed?seed->second:fc_get_u8(definition+35));
    fc_set_u8(actor+PC_ACTOR_TEAM,seed?seed->team:fc_get_u8(definition+28));
    fc_set_u16(actor+PC_ACTOR_NUMBER,seed?seed->number:fc_get_u16(definition));
    fc_set_u8(actor+PC_ACTOR_GROUP,seed?seed->group:fc_get_u8(definition+29));
    fc_set_u8(actor+PC_ACTOR_CLASS,seed?seed->kind:fc_get_u8(definition+4));
    uint8_t level=seed?seed->damage_kind:fc_get_u8(definition+31);
    fc_set_u8(actor+PC_ACTOR_DAMAGE_KIND,level<15?level:15);
    fc_set_u8(actor+PC_ACTOR_BANDS,seed?seed->bands:fc_get_u8(definition+32));
    fc_set_u8(actor+PC_ACTOR_CHANNEL,seed?seed->channel:fc_get_u8(definition+33));
    fc_set_u8(actor+PC_ACTOR_CHANNEL_HANDLE,255);
    fc_set_u16(actor+PC_ACTOR_HEALTH,seed?seed->health:fc_get_u16(definition+24));
    fc_set_u16(actor+PC_ACTOR_CONTACT_DAMAGE,seed?seed->damage:fc_get_u16(definition+26));
    fc_set_u8(actor+PC_ACTOR_BYTE_35,seed?seed->marker:fc_get_u8(definition+30));
    uint32_t flags=seed?seed->flags:fc_get_u32(definition+20);
    fc_set_u16(actor+PC_ACTOR_MAX_HEALTH,fc_get_u16(actor+PC_ACTOR_HEALTH));
    /* Protected actors enter the world with the one-shot end guard set. */
    flags&=~(uint32_t)FC_ACTOR_CHANNEL_ACTIVE;
    if (flags&FC_ACTOR_REJECT_HITS) flags|=FC_ACTOR_END_GUARD;
    fc_set_u32(actor+PC_ACTOR_FLAGS,flags);
}

static uint32_t coordinate(const FcActorSeed *seed,uint32_t definition,unsigned axis) {
    return seed?seed->position[axis]:fc_get_u32(definition+8+4*axis);
}

void fc_initialize_actor(FcActorMessage message) {
    uint32_t actor=message.actor;
    const FcActorRequest *local=message.request;
    for (unsigned slot=0;slot<4;slot++) fc_set_u8(actor+PC_ACTOR_INBOX+slot*2,0);
    int link=local && local->target==FC_ACTOR_LINKED_MODEL;
    const FcActorSeed *seed=local && !link?&local->seed:NULL;
    uint32_t hooks=local?0:fc_actor_hooks(message);
    uint32_t definition=local?(link?local->link.definition:0):fc_actor_definition(message);
    bind_descriptor(actor,definition,hooks,seed);
    uint32_t references=local?0:fc_actor_references(message);
    if (link || references) {
        uint32_t resource=link?local->link.model_slot:fc_get_u32(references+8);
        uint32_t model=resource?fc_get_u32(resource):0;
        fc_initialize_model(actor+PC_ACTOR_MODEL,model,fc_get_u32(actor+PC_ACTOR_FLAGS));
        resource=link?local->link.remains_slot:fc_get_u32(references+16);
        fc_set_u32(actor+PC_ACTOR_REMAINS,resource?fc_get_u32(resource):0);
    } else {
        for (unsigned i=0;i<PC_BASIS_WORDS;i++)
            fc_set_u32(actor+PC_ACTOR_BASIS+4*i,fc_get_u32(PC_MODEL_IDENTITY+4*i));
        fc_set_u32(actor+PC_ACTOR_REMAINS,0);
        fc_set_u32(actor+PC_ACTOR_MODEL,0);
        fc_set_u32(actor+PC_ACTOR_VOLUME_RADIUS,0);
        fc_set_u16(actor+PC_ACTOR_HEIGHT,0);
        fc_set_u16(actor+PC_ACTOR_RADIUS,0);
        fc_set_u8(actor+PC_ACTOR_MODEL+PC_SHAPE_DRAW_FLAGS,0);
    }
    for (unsigned i=0;i<3;i++)
        fc_set_u32(actor+PC_ACTOR_X+4*i,coordinate(seed,definition,i));
    fc_set_u32(actor+PC_ACTOR_BOUND_CENTER,coordinate(seed,definition,0));
    fc_set_u32(actor+PC_ACTOR_CENTER_Y,coordinate(seed,definition,1));
    uint32_t z=coordinate(seed,definition,2);
    fc_set_u32(actor+120,0);
    fc_set_u32(actor+124,0);
    fc_set_u32(actor+PC_ACTOR_CENTER_Z,z);
    fc_set_u32(actor+128,0);
    fc_set_u32(actor+132,0);
    fc_set_u32(actor+136,0);
    fc_set_u16(actor+144,0x7f00);
    fc_set_u32(actor+PC_ACTOR_KILLER,UINT32_MAX);
    fc_queue_actor_effect(actor);
}

void fc_initialize_local_actor(uint32_t actor,const FcActorRequest *request) {
    fc_initialize_actor(fc_init_message(actor,request));
}

static void place_center(uint32_t actor) {
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    /* A missing socket resource leaves the center at the socket itself. */
    if (!model) return;
    uint32_t boxes=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
    uint32_t frame=(int16_t)fc_get_u16(actor+PC_ACTOR_FRAME);
    fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),
                   fc_game_pointer(pc_contact_boxes(boxes,frame)),
                   fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
}

static FcActorSeed inherit_actor(uint32_t owner,uint8_t kind) {
    return (FcActorSeed){
        .kind=kind,
        .number=fc_get_u16(owner+PC_ACTOR_NUMBER),
        .group=fc_get_u8(owner+PC_ACTOR_GROUP),
        .team=fc_get_u8(owner+PC_ACTOR_TEAM),
        .flags=fc_get_u32(owner+PC_ACTOR_FLAGS),
        .health=fc_get_u16(owner+PC_ACTOR_HEALTH),
        .damage=fc_get_u16(owner+PC_ACTOR_CONTACT_DAMAGE)
    };
}

uint32_t fc_attach_player_proxy(uint32_t owner) {
    FcActorRequest request={
        .target=FC_ACTOR_PLAYER_PROXY,.proxy_owner=owner,
        .seed=inherit_actor(owner,FC_CLASS_PLAYER_PROXY)
    };
    /* The proxy never supplies a mission marker. Its team colors are
       sampled after the socket has been evaluated. */
    fc_model_socket(owner+PC_ACTOR_MODEL,0,request.seed.position);
    request.seed.first=fc_get_u8(owner+PC_ACTOR_ROUTE_FIRST);
    request.seed.second=fc_get_u8(owner+PC_ACTOR_ROUTE_SECOND);
    return fc_create_local_actor(&request);
}

void fc_initialize_proxy(uint32_t actor,const FcActorRequest *request) {
    fc_initialize_local_actor(actor,request);
    fc_set_u32(actor+PC_PROXY_OWNER,request->proxy_owner);
    fc_initialize_model(actor+PC_ACTOR_MODEL,fc_get_u32(request->proxy_owner+224),0);
    uint32_t draw=actor+PC_ACTOR_MODEL+PC_SHAPE_DRAW_FLAGS;
    fc_set_u8(draw,fc_get_u8(draw)|0x30);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    if (model) fc_clip_initialize(fc_get_u32(model+PC_MODEL_ANIMATIONS),actor+PC_PROXY_ANIMATION,1,0);
    fc_set_u32(actor+PC_ACTOR_REMAINS,0);
    for (unsigned i=0;i<3;i++) fc_set_u32(actor+PC_ACTOR_X+4*i,request->seed.position[i]);
    uint32_t mode=fc_get_u32(actor+PC_ACTOR_FLAGS);
    fc_set_u32(actor+PC_ACTOR_FLAGS,(mode&0xbfffffffu)|0xa20210u);
    place_center(actor);
}

uint32_t fc_create_remains(uint32_t actor) {
    uint32_t duration=fc_remains_duration(fc_get_u32(actor+PC_ACTOR_FLAGS));
    if (duration) {
        uint32_t definition[9]={fc_get_u32(actor+PC_ACTOR_ID)+0x10000};
        uint32_t model=fc_get_u32(actor+PC_ACTOR_REMAINS);
        if (fc_create_prop(definition,model,duration,actor+PC_ACTOR_BASIS)) return UINT32_MAX;
    }
    /* A failed prop creation can change both the reference and flags. */
    enum FcActorHandler kind=fc_get_u32(actor+PC_ACTOR_METHOD);
    uint32_t part=kind==FC_ACTOR_CARRIER?fc_get_u32(actor+PC_ACTOR_PARTS):0;
    /* Only the immediate patrol death requests an effect on this path.
       An end event from a later animation has no view sample to inherit. */
    uint32_t view_x=0;
    if (kind==FC_ACTOR_RIG && fc_get_u8(actor+PC_PATROL_MODE)!=FC_PATROL_DYING)
        view_x=fc_get_u32(PC_VIEW_CENTERS+4);
    FcActorRequest request={
        .target=FC_ACTOR_REMAINS,
        .wreck={fc_get_u32(actor+PC_ACTOR_REMAINS),actor+PC_ACTOR_BASIS},
        .seed={
            .kind=FC_CLASS_REMAINS,
            .flags=fc_remains_descriptor_flags(fc_get_u32(actor+PC_ACTOR_FLAGS)),
            .team=fc_wreckage_tag(kind,fc_get_u8(actor+PC_ACTOR_BANDS),part,view_x)
        }
    };
    for (unsigned i=0;i<3;i++) request.seed.position[i]=fc_get_u32(actor+PC_ACTOR_X+4*i);
    uint32_t wreck=fc_create_local_actor(&request);
    return fc_get_u32(wreck+PC_ACTOR_ID);
}

void fc_initialize_remains(uint32_t actor,const FcActorRequest *request) {
    fc_initialize_local_actor(actor,request);
    fc_initialize_model(actor+PC_ACTOR_MODEL,request->wreck.model,0);
    for (unsigned i=0;i<36;i+=4)
        fc_set_u32(actor+PC_ACTOR_BASIS+i,fc_get_u32(request->wreck.pose+i));
    for (unsigned i=0;i<12;i+=4)
        fc_set_u32(actor+120+i,fc_get_u32(actor+PC_ACTOR_FORWARD+i));
    place_center(actor);
}

uint32_t fc_create_part(uint32_t owner,uint32_t definition,unsigned index,
                        uint32_t model_slot,int squad) {
    uint8_t flags=fc_get_u8(definition+PC_OWNER_DEF_PART_FLAGS+index);
    unsigned socket=squad?index:fc_carrier_socket(flags);
    FcActorRequest request={
        .target=FC_ACTOR_COMPOUND_PART,
        .seed=inherit_actor(owner,FC_CLASS_COMPOUND_PART),
        .part={
            .parent=owner,.model_slot=model_slot,.socket=socket,.flags=flags,
            .speed=fc_part_speed((int16_t)fc_get_u16(definition+PC_OWNER_DEF_SPEED)),
            .heading=(int16_t)fc_get_u16(definition+PC_OWNER_DEF_HEADING)
        }
    };
    request.seed.flags=fc_part_inherited_flags(request.seed.flags);
    request.seed.damage_kind=fc_part_damage_kind(fc_get_u8(owner+PC_ACTOR_DAMAGE_KIND));
    request.seed.first=fc_get_u8(owner+PC_ACTOR_ROUTE_FIRST);
    request.seed.second=fc_get_u8(owner+PC_ACTOR_ROUTE_SECOND);
    request.seed.bands=fc_get_u8(definition+(squad?PC_SQUAD_DEF_BANDS:PC_CARRIER_DEF_BANDS)+index);
    fc_model_socket(owner+PC_ACTOR_MODEL,socket,request.seed.position);
    return fc_create_local_actor(&request);
}

void fc_initialize_part(uint32_t actor,const FcActorRequest *request) {
    const FcPartStart *part=&request->part;
    fc_initialize_local_actor(actor,request);
    fc_set_u16(actor+PC_HINGE_FLAGS,part->flags);
    fc_set_u32(actor+PC_HINGE_PARENT,part->parent);
    if (part->model_slot) {
        fc_initialize_model(actor+PC_ACTOR_MODEL,fc_get_u32(part->model_slot),0);
        uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
        uint32_t clips=model?fc_get_u32(model+PC_MODEL_ANIMATIONS):0;
        if (clips) fc_clip_initialize(clips,actor+PC_MOTION_ANIMATION,1,0);
    } else {
        fc_set_u32(actor+PC_ACTOR_MODEL,0);
        fc_set_u32(actor+PC_ACTOR_VOLUME_RADIUS,0);
        for (unsigned i=0;i<3;i++)
            fc_set_u32(actor+PC_ACTOR_BOUND_CENTER+4*i,request->seed.position[i]);
    }
    fc_set_u8(actor+PC_HINGE_LATCH,FC_HINGE_IDLE);
    fc_set_u32(actor+PC_ACTOR_REMAINS,0);
    FcSocketHeading heading=ev_socket_heading(part->heading);
    if (heading.limit_yaw) {
        uint32_t high=actor+PC_HINGE_FLAGS_HIGH;
        fc_set_u8(high,fc_get_u8(high)|(FC_HINGE_LIMIT_YAW>>8));
    }
    uint16_t flags=fc_get_u16(actor+PC_HINGE_FLAGS);
    fc_set_u16(actor+PC_HINGE_HOME,heading.home);
    fc_set_u8(actor+PC_HINGE_SOCKET,part->socket);
    /* Even a speed hinge starts with the authored fixed yaw. A replaced
       parent selects world space, but the original supplies the angle. */
    uint16_t yaw=0;
    if (flags&FC_HINGE_FIXED_YAW) {
        yaw=heading.home;
        uint32_t parent=fc_get_u32(actor+PC_HINGE_PARENT);
        if (fc_get_u16(parent+PC_PARENT_FLAGS)&FC_HINGE_PARENT_WORLD) {
            yaw=fc_hinge_angle(yaw,fc_get_u16(part->parent+PC_PARENT_YAW));
            fc_set_u16(actor+PC_HINGE_HOME,yaw);
        }
    }
    fc_set_u16(actor+PC_HINGE_YAW,yaw);
    fc_set_u16(actor+PC_HINGE_PITCH,0);
    fc_set_u32(actor+PC_HINGE_RATE,ev_socket_rate((int32_t)part->speed));
    for (unsigned i=0;i<3;i++) fc_set_u32(actor+PC_ACTOR_X+4*i,request->seed.position[i]);
    if (flags&FC_HINGE_NO_WEAPON) {
        fc_set_u8(actor+PC_HINGE_SELECTOR,0);
    } else {
        for (unsigned i=PC_HINGE_WEAPON;i<PC_MOTION_ANIMATION;i+=4)
            fc_set_u32(actor+i,fc_get_u32(part->parent+i));
        fc_set_u32(actor+PC_ACTOR_EVENT_SCRIPT,fc_get_u32(part->parent+PC_ACTOR_EVENT_SCRIPT));
    }
    uint32_t address=actor+PC_ACTOR_FLAGS;
    FcSocketFlags state=ev_socket_flags(fc_get_u32(address),flags);
    fc_set_u32(address,state.first);
    if (state.attached) fc_set_u32(address,state.linked);
    fc_set_u32(address,ev_socket_lock_flags(fc_get_u32(address),state.clear_lock_loss));
    place_center(actor);
}

static void place_link(uint32_t actor,uint32_t height,int16_t yaw,int8_t layer,uint8_t flags) {
    uint32_t *position=fc_game_pointer(actor+PC_ACTOR_X);
    int32_t rank=layer==0?-1:layer==1?-2:layer-2;
    fc_set_u32(actor+PC_ACTOR_Y,height+fc_ranked_floor(position,rank));
    uint32_t sine,cosine,base=actor+PC_ACTOR_BASIS;
    if (flags&1) {
        /* Sample again at the adjusted height. The normal can now
           belong to a different face than the first support. */
        uint32_t normal[3]={0,65536,0}; /* no terrain keeps world up */
        fc_set_u32(actor+PC_ACTOR_Y,height+fc_floor_height(position,normal,NULL,NULL));
        fc_sincos(yaw,pc_quarter_wave(),&sine,&cosine);
        const uint32_t heading[3]={cosine,0,sine};
        fc_orientation(FC_UP_HEADING,normal,heading,fc_game_pointer(base),
                       fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
    } else {
        fc_sincos(yaw,pc_quarter_wave(),&sine,&cosine);
        const uint32_t basis[9]={cosine,0,0u-sine, 0,65536,0, sine,0,cosine};
        for (unsigned i=0;i<9;i++) fc_set_u32(base+4*i,basis[i]);
    }
}

void fc_initialize_link(FcActorMessage message) {
    uint32_t actor=message.actor;
    const FcActorRequest *local=message.request;
    uint32_t definition=local?local->link.definition:fc_actor_definition(message);
    /* Class 24 edits the shared template before common setup. The old
       class selection survives any changes made by effect callbacks. */
    if (fc_get_u8(definition+PC_COMPONENT_DEF_CLASS)==24)
        fc_set_u8(definition+PC_COMPONENT_DEF_CLASS,FC_CLASS_LINKED_MODEL);
    int compound=fc_component_builds_link(fc_get_u8(definition+PC_COMPONENT_DEF_CLASS));
    fc_initialize_actor(message);
    if (compound) {
        uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
        fc_set_u32(actor+PC_ACTOR_FLAGS,(flags&0xffefdef7u)|17);
        place_link(actor,(uint32_t)(int16_t)fc_get_u16(definition+PC_COMPONENT_DEF_HEIGHT)<<4,
                   (int16_t)fc_get_u16(definition+PC_COMPONENT_DEF_LINK_YAW),
                   (int8_t)fc_get_u8(definition+PC_COMPONENT_DEF_LAYER),
                   fc_get_u8(definition+PC_COMPONENT_DEF_LINK_FLAGS));
    } else {
        place_link(actor,fc_get_u32(definition+PC_LINKED_DEF_HEIGHT),
                   (int16_t)fc_get_u16(definition+PC_LINKED_DEF_YAW),
                   (int8_t)fc_get_u8(definition+PC_LINKED_DEF_LAYER),
                   fc_get_u8(definition+PC_LINKED_DEF_FLAGS));
    }
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t clips=model?fc_get_u32(model+PC_COMPONENT_MODEL_ANIM):0;
    if (clips) fc_clip_initialize(clips,actor+PC_LINKED_ANIMATION,1,0);
    place_center(actor);
    fc_set_u32(actor+PC_LINKED_PARENT,0);
}
