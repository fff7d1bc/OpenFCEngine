/* Runtime actors inherit selected values. Models and callbacks keep the
   original live records even when the owner changes during construction. */
#include <assert.h>
#include <string.h>
#include <stdlib.h>
#include "actor_factory_queries.h"
#include "terrain_queries.h"
#include "gameplay/actors/actor_factory.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "wreckage_queries.h"
#include "gameplay/actors/rewrite_component_layout.h"
#include "gameplay/actors/rewrite_part_layout.h"
#include "gameplay/actors/rewrite_patrol_layout.h"
#include "prop_queries.h"
#include "gameplay/physics/floor.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "math/normal_table.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/effects/actor_effects.h"
#include "rendering/models/animation.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/view/rewrite_view_layout.h"

uint32_t fc_create_remains(uint32_t actor);
uint32_t fc_common_actor_method(FcActorMessage message) { (void)message; abort(); }

enum {
    OWNER=0x10000, CHILD=0x10200, DEFINITION=0x10401, SLOT=0x10500,
    MODEL=0x10600, BOXES=0x10700, PACKED=0x10800, HOOKS=0x10900
};
static _Alignas(uint32_t) uint8_t arena[65536],tables[65536],world[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={arena,sizeof arena},[0x48]={tables,sizeof tables},[0x4a]={world,sizeof world}
};
static unsigned effects,sockets,clips,props,children;
static int success;
static enum FcActorHandler target;

void fc_queue_actor_effect(uint32_t actor) {
    assert(actor==CHILD && fc_get_u32(actor+PC_ACTOR_KILLER)==UINT32_MAX);
    effects++;
    if (target==FC_ACTOR_COMPOUND_PART) fc_set_u32(SLOT,MODEL);
}
static void socket_point(uint32_t instance,uint32_t slot,void *out) {
    assert(instance==OWNER+PC_ACTOR_MODEL);
    uint32_t point[3]={100+slot,200+slot,300+slot};
    memcpy(out,point,sizeof point);
    fc_set_u16(OWNER+PC_ACTOR_HEALTH,8);
    fc_set_u8(OWNER+PC_ACTOR_U_SHIFT,9);
    sockets++;
}
void fc_clip_initialize(uint32_t header,uint32_t state,int forward,uint32_t index) {
    assert(header==0xcafe && forward==1 && index==0);
    assert(state==CHILD+PC_MOTION_ANIMATION || state==CHILD+PC_PROXY_ANIMATION);
    fc_set_u16(CHILD+PC_ACTOR_FRAME,1);
    clips++;
}
static int capture_wreck(uint32_t id,uint32_t model,uint32_t duration,uint32_t pose) {
    assert(id==0x1002a && model==MODEL+32);
    assert(duration==18000 && pose==OWNER+PC_ACTOR_BASIS);
    fc_set_u32(OWNER+PC_ACTOR_REMAINS,MODEL);
    fc_set_u32(OWNER+PC_ACTOR_FLAGS,0);
    props++;
    return success;
}
static uint32_t capture(const FcActorRequest *request) {
    target=request->target;
    children++;
    fc_set_u32(CHILD+PC_ACTOR_ID,77);
    assert(target==FC_ACTOR_COMPOUND_PART || target==FC_ACTOR_PLAYER_PROXY ||
           target==FC_ACTOR_REMAINS);
    fc_test_initialize_child(CHILD,request);
    return CHILD;
}
static uint32_t rank_sample(const volatile uint32_t p[3],int32_t rank) {
    assert(rank==-2);
    for (unsigned i=0;i<3;i++) assert(p[i]==fc_get_u32(CHILD+PC_ACTOR_X+4*i));
    return 40;
}
static uint32_t ground(const volatile uint32_t p[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(p[1]==24 && !material && !support && normal);
    normal[0]=10; normal[1]=65536; normal[2]=0;
    return 44;
}
/* Unexpected allocation means the fixture failed to intercept a child. */
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    (void)target; (void)message; abort();
}
uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {
    (void)bytes; (void)kind; abort();
}

static void reset(void) {
    memset(arena,0,sizeof arena);
    fc_set_u32(MODEL+PC_MODEL_CONTACT_BOXES,BOXES);
    fc_set_u32(MODEL+PC_MODEL_ANIMATIONS,0xcafe);
    fc_set_u32(PC_NORM_TABLE,HOOKS);
    /* A synthetic quarter wave and one reciprocal root for yaw -1. */
    fc_set_u16(PC_QUARTER_WAVE+2,5);
    fc_set_u16(PC_QUARTER_WAVE+2*1023,3);
    fc_set_u16(HOOKS+2*644,32|20);
    for (unsigned i=0;i<3;i++) fc_set_u32(PC_MODEL_IDENTITY+16*i,65536);
    fc_set_u16(pc_contact_boxes(BOXES,0)+PC_BOX_VOLUME_RADIUS,17);
    fc_set_u16(pc_contact_boxes(BOXES,1),2);
    fc_set_u32(OWNER+PC_ACTOR_ID,42);
    fc_set_u16(OWNER+PC_ACTOR_HEALTH,29);
    fc_set_u8(OWNER+PC_ACTOR_U_SHIFT,7);
    fc_set_u32(OWNER+PC_ACTOR_FLAGS,0x80002000);
    fc_set_u8(OWNER+PC_ACTOR_DAMAGE_KIND,0x8a);
    fc_set_u16(OWNER+PC_PARENT_FLAGS,0x1000); /* world heading */
    fc_set_u16(OWNER+PC_PARENT_YAW,33);
    fc_set_u32(OWNER+PC_HINGE_WEAPON,0xabcdef);
    fc_set_u32(OWNER+PC_ACTOR_EVENT_SCRIPT,101);
    fc_set_u32(OWNER+PC_ACTOR_REMAINS,MODEL+32);
    effects=sockets=clips=props=children=0;
    target=FC_ACTOR_NONE;
}

int main(void) {
    fc_test_factory(capture,socket_point);
    fc_test_wreck_prop(capture_wreck);
    fc_test_terrain(ground,rank_sample,NULL,NULL);
    /* A child request forwarded to the wrong handler must not initialize
       a wreck from the first two fields of a mounted part. Both fields
       also point to valid data if misread as a model and a pose. */
    reset();
    FcActorRequest part={.target=FC_ACTOR_COMPOUND_PART,
                         .part={.parent=MODEL,.model_slot=OWNER+PC_ACTOR_BASIS}};
    FcActorMessage init=fc_init_message(CHILD,&part);
    assert(!fc_remains_method(init));
    assert(!effects && !sockets && !clips && !fc_get_u32(CHILD+PC_ACTOR_MODEL));
    reset();
    fc_set_u32(OWNER+224,MODEL);
    assert(fc_attach_player_proxy(OWNER)==CHILD);
    assert(effects==1 && sockets==1 && clips==1);
    /* Bounds come from frame zero, but the center follows the selected frame. */
    assert(fc_get_u32(CHILD+PC_ACTOR_VOLUME_RADIUS)==17*16);
    assert(fc_get_u32(CHILD+PC_ACTOR_BOUND_CENTER)==fc_get_u32(CHILD+PC_ACTOR_X)+2*16);
    assert(fc_get_u32(CHILD+PC_PROXY_OWNER)==OWNER);
    assert(fc_get_u16(CHILD+PC_ACTOR_MAX_HEALTH)==29);
    assert(fc_get_u8(CHILD+PC_ACTOR_U_SHIFT)==9);
    assert(fc_get_u8(CHILD+PC_ACTOR_MARKER_STYLE)==0);
    assert(fc_get_u8(CHILD+PC_ACTOR_MODEL+PC_SHAPE_DRAW_FLAGS)==0x30);

    reset();
    fc_set_u8(DEFINITION+PC_OWNER_DEF_PART_FLAGS,0x22); /* fixed and speed */
    fc_set_u16(DEFINITION+PC_OWNER_DEF_HEADING,(uint16_t)-20);
    assert(fc_create_part(OWNER,DEFINITION,0,SLOT,0)==CHILD);
    assert(effects==1 && sockets==1 && clips==1);
    /* Bounds come from frame zero, but the center follows the selected frame. */
    assert(fc_get_u32(CHILD+PC_ACTOR_VOLUME_RADIUS)==17*16);
    assert(fc_get_u32(CHILD+PC_ACTOR_BOUND_CENTER)==fc_get_u32(CHILD+PC_ACTOR_X)+2*16);
    assert(fc_get_u16(CHILD+PC_HINGE_HOME)==53 && fc_get_u16(CHILD+PC_HINGE_YAW)==53);
    assert(fc_get_u16(CHILD+PC_HINGE_FLAGS)&0x4000); /* limited yaw */
    assert(fc_get_u32(CHILD+PC_HINGE_PARENT)==OWNER && fc_get_u32(CHILD+PC_ACTOR_X)==102);
    assert(fc_get_u32(CHILD+PC_HINGE_WEAPON)==0xabcdef);
    assert(fc_get_u32(CHILD+PC_ACTOR_EVENT_SCRIPT)==101);
    assert(fc_get_u8(CHILD+PC_ACTOR_U_SHIFT)==7 && fc_get_u8(CHILD+PC_ACTOR_DAMAGE_KIND)==10);
    assert(!(fc_get_u32(CHILD+PC_ACTOR_FLAGS)&0x80002000));

    reset();
    fc_set_u8(DEFINITION+PC_OWNER_DEF_PART_FLAGS+3,4); /* no weapon */
    fc_set_u8(DEFINITION+PC_SQUAD_DEF_BANDS+3,17);
    assert(fc_create_part(OWNER,DEFINITION,3,0,1)==CHILD);
    assert(!fc_get_u32(CHILD+PC_ACTOR_MODEL) && !clips);
    assert(fc_get_u32(CHILD+PC_ACTOR_BOUND_CENTER)==103);
    assert(!fc_get_u32(CHILD+PC_ACTOR_EVENT_SCRIPT) && fc_get_u8(CHILD+PC_ACTOR_BANDS)==17);

    /* A direct patrol death checks effect visibility immediately.
       An animation ending later has no such view sample. */
    for (unsigned delayed=0;delayed<2;delayed++) {
        reset();
        fc_set_u32(OWNER+PC_ACTOR_METHOD,FC_ACTOR_RIG);
        fc_set_u32(OWNER+PC_ACTOR_REMAINS,MODEL);
        fc_set_u32(PC_VIEW_CENTERS+4,0x1842a);
        fc_set_u8(OWNER+PC_PATROL_MODE,delayed?7:1);
        assert(fc_create_remains(OWNER)==77);
        assert(!props && children==1);
        assert(fc_get_u8(CHILD+PC_ACTOR_TEAM)==(delayed?0:42));
    }

    for (success=0;success<2;success++) {
        reset();
        fc_set_u32(OWNER+PC_ACTOR_FLAGS,0x1000);
        fc_set_u32(OWNER+PC_ACTOR_METHOD,FC_ACTOR_LINKED_MODEL);
        fc_set_u32(OWNER+PC_ACTOR_FORWARD,456);
        fc_wreckage_motion(0x56);
        assert(fc_create_remains(OWNER)==(success?UINT32_MAX:77));
        assert(props==1 && children==(unsigned)!success);
        if (!success) {
            assert(fc_get_u8(CHILD+PC_ACTOR_TEAM)==0x56);
            assert(fc_get_u32(CHILD+120)==456);
            assert(fc_get_u32(CHILD+PC_ACTOR_FLAGS)==(FC_ACTOR_END_GUARD|209));
        }
    }

    reset();
    fc_set_u32(SLOT,MODEL);
    fc_set_u8(DEFINITION+PC_COMPONENT_DEF_CLASS,FC_CLASS_TURRET);
    fc_set_u8(DEFINITION+PC_COMPONENT_DEF_LAYER,1);
    fc_set_u16(DEFINITION+PC_COMPONENT_DEF_HEIGHT,UINT16_MAX);
    fc_set_u16(DEFINITION+PC_COMPONENT_DEF_LINK_YAW,UINT16_MAX);
    fc_set_u8(DEFINITION+PC_COMPONENT_DEF_LINK_FLAGS,1);
    FcActorRequest link={.target=FC_ACTOR_LINKED_MODEL,.link={DEFINITION,SLOT,0}};
    fc_initialize_link(fc_init_message(CHILD,&link));
    assert(fc_get_u32(CHILD+PC_ACTOR_Y)==28 && fc_get_u32(CHILD+PC_ACTOR_BASIS)==0u-98304);
    assert(fc_get_u32(CHILD+PC_LINKED_PARENT)==0 && clips==1 && fc_get_u32(CHILD+PC_ACTOR_BASIS+12)==10);

    reset();
    fc_set_u32(PACKED+8,DEFINITION);
    fc_set_u32(PACKED+12,HOOKS);
    fc_set_u32(HOOKS+0x24,23);
    fc_set_u8(DEFINITION+PC_COMPONENT_DEF_CLASS,24);
    fc_set_u8(DEFINITION+PC_LINKED_DEF_LAYER,1);
    fc_set_u16(DEFINITION+PC_LINKED_DEF_YAW,UINT16_MAX);
    fc_initialize_link(fc_actor_message(FC_ACTOR_INIT_METHOD,CHILD,PACKED,0));
    assert(fc_get_u8(DEFINITION+PC_COMPONENT_DEF_CLASS)==FC_CLASS_LINKED_MODEL);
    assert(fc_get_u32(CHILD+PC_ACTOR_HIT_SCRIPT)==23);
    assert(fc_get_u32(CHILD+PC_ACTOR_Y)==40 && fc_get_u32(CHILD+PC_ACTOR_BASIS+8)==10);

    /* Mission loading borrows the same live keys as an order but the
       transient setup has no address in the world image. */
    reset();
    fc_set_u32(SLOT,MODEL);
    fc_set_u32(PACKED+8,SLOT);
    fc_set_u32(PACKED+16,SLOT);
    fc_set_u32(HOOKS+0x24,23);
    fc_set_u32(HOOKS+0x28,47);
    fc_set_u32(HOOKS+0x2c,72);
    fc_set_u8(DEFINITION+4,FC_CLASS_SQUAD);
    fc_set_u32(DEFINITION+8,0x76543210);
    FcActorSetup setup={FC_ACTOR_SQUAD,PACKED,DEFINITION,HOOKS};
    fc_initialize_actor((FcActorMessage){.method=FC_ACTOR_INIT_METHOD,.actor=CHILD,.setup=&setup});
    assert(fc_get_u8(CHILD+PC_ACTOR_CLASS)==FC_CLASS_SQUAD && fc_get_u32(CHILD+PC_ACTOR_MODEL)==MODEL && effects==1);
    assert(fc_get_u32(CHILD+PC_ACTOR_X)==0x76543210 && fc_get_u32(CHILD+PC_ACTOR_REMAINS)==MODEL);
    assert(fc_get_u32(CHILD+PC_ACTOR_HIT_SCRIPT)==23 && fc_get_u32(CHILD+PC_ACTOR_RETIRE_SCRIPT)==47);
    assert(fc_get_u32(CHILD+PC_ACTOR_EVENT_SCRIPT)==72);
    return 0;
}
