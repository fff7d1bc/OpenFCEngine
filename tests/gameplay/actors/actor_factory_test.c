/* Runtime actors inherit selected values. Models and callbacks keep the
   original live records even when the owner changes during construction. */
#include <assert.h>
#include <string.h>
#include "gameplay/actors/actor_factory.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/native_hinge.h"
#include "gameplay/actors/native_linkstate.h"
#include "gameplay/actors/rewrite_component_layout.h"
#include "gameplay/actors/rewrite_linkstate.h"
#include "gameplay/actors/rewrite_part_layout.h"
#include "gameplay/actors/rewrite_patrol_layout.h"
#include "gameplay/actors/rewrite_props.h"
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

enum {
    OWNER=0x10000, CHILD=0x10200, DEFINITION=0x10401, SLOT=0x10500,
    MODEL=0x10600, BOXES=0x10700, PACKED=0x10800, HOOKS=0x10900
};
static _Alignas(uint32_t) uint8_t arena[65536],tables[65536],world[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={arena,sizeof arena},[0x48]={tables,sizeof tables},[0x4a]={world,sizeof world}
};
static unsigned effects,models,points,sockets,clips,props,children;
static int success;
static enum FcActorHandler target;

void fc_queue_actor_effect(uint32_t actor) {
    assert(actor==CHILD && fc_get_u32(actor+PC_ACTOR_KILLER)==UINT32_MAX);
    effects++;
    if (target==FC_ACTOR_COMPOUND_PART) fc_set_u32(SLOT,MODEL);
}
void fc_model_socket(uint32_t instance,uint32_t slot,void *out) {
    assert(instance==OWNER+PC_ACTOR_MODEL);
    uint32_t point[3]={100+slot,200+slot,300+slot};
    memcpy(out,point,sizeof point);
    fc_set_u16(OWNER+PC_ACTOR_HEALTH,8);
    fc_set_u8(OWNER+PC_ACTOR_ROUTE_FIRST,9);
    sockets++;
}
void fc_initialize_model(uint32_t view,uint32_t model,uint32_t flags) {
    (void)flags;
    assert(view==CHILD+PC_ACTOR_MODEL && model==MODEL);
    fc_set_u32(view,model);
    fc_set_u16(view+PC_SHAPE_FRAME,0);
    fc_set_u8(view+PC_SHAPE_DRAW_FLAGS,1);
    models++;
}
void fc_clip_initialize(uint32_t header,uint32_t state,int forward,uint32_t index) {
    assert(header==0xcafe && forward==1 && index==0);
    assert(state==CHILD+PC_MOTION_ANIMATION || state==CHILD+PC_PROXY_ANIMATION);
    fc_set_u16(CHILD+PC_ACTOR_FRAME,1);
    clips++;
}
void fc_model_point(const void *pose,const void *point,void *out) {
    assert(pose==fc_game_pointer(CHILD+PC_ACTOR_BASIS));
    unsigned frame=fc_get_u16(CHILD+PC_ACTOR_FRAME);
    assert(point==fc_game_pointer(pc_contact_boxes(BOXES,frame)));
    assert(out==fc_game_pointer(CHILD+PC_ACTOR_BOUND_CENTER));
    points++;
}
int fc_create_prop(const void *definition,uint32_t model,uint32_t duration,uint32_t pose) {
    assert(*(const uint32_t *)definition==0x1002a && model==MODEL+32);
    assert(duration==FC_REMAINS_TIME && pose==OWNER+PC_ACTOR_BASIS);
    fc_set_u32(OWNER+PC_ACTOR_REMAINS,MODEL);
    fc_set_u32(OWNER+PC_ACTOR_FLAGS,0);
    props++;
    return success;
}
uint32_t fc_create_local_actor(const FcActorRequest *request) {
    target=request->target;
    children++;
    fc_set_u32(CHILD+PC_ACTOR_ID,77);
    switch (target) {
    case FC_ACTOR_COMPOUND_PART: fc_initialize_part(CHILD,request); break;
    case FC_ACTOR_PLAYER_PROXY: fc_initialize_proxy(CHILD,request); break;
    case FC_ACTOR_REMAINS: fc_initialize_remains(CHILD,request); break;
    default: assert(0);
    }
    return CHILD;
}
uint32_t fc_ranked_floor(const volatile uint32_t p[3],int32_t rank) {
    assert(p==fc_game_pointer(CHILD+PC_ACTOR_X) && rank==-2);
    return 40;
}
uint32_t fc_floor_height(const volatile uint32_t p[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(p[1]==24 && !material && !support && normal[1]==65536);
    normal[0]=10;
    return 44;
}
void fc_sincos(uint32_t angle,const volatile uint16_t *wave,volatile uint32_t *sine,
               volatile uint32_t *cosine) {
    assert(angle==UINT32_MAX && wave==pc_quarter_wave());
    *sine=5; *cosine=6;
}
void fc_orientation(FcBasis kind,const volatile uint32_t axis[3],
                    const volatile uint32_t *hint,volatile uint32_t out[9],
                    const volatile uint16_t *roots) {
    assert(kind==FC_UP_HEADING && axis[0]==10 && hint[0]==6 && !hint[1] && hint[2]==5);
    assert(out==fc_game_pointer(CHILD+PC_ACTOR_BASIS) && roots==fc_game_pointer(HOOKS));
    out[0]=123;
}

static void reset(void) {
    memset(arena,0,sizeof arena);
    fc_set_u32(MODEL+PC_MODEL_CONTACT_BOXES,BOXES);
    fc_set_u32(MODEL+PC_MODEL_ANIMATIONS,0xcafe);
    fc_set_u32(PC_NORM_TABLE,HOOKS);
    fc_set_u32(OWNER+PC_ACTOR_ID,42);
    fc_set_u16(OWNER+PC_ACTOR_HEALTH,29);
    fc_set_u8(OWNER+PC_ACTOR_ROUTE_FIRST,7);
    fc_set_u32(OWNER+PC_ACTOR_FLAGS,0x80002000);
    fc_set_u8(OWNER+PC_ACTOR_DAMAGE_KIND,0x8a);
    fc_set_u16(OWNER+PC_PARENT_FLAGS,FC_HINGE_PARENT_WORLD);
    fc_set_u16(OWNER+PC_PARENT_YAW,33);
    fc_set_u32(OWNER+PC_HINGE_WEAPON,0xabcdef);
    fc_set_u32(OWNER+PC_ACTOR_EVENT_SCRIPT,101);
    fc_set_u32(OWNER+PC_ACTOR_REMAINS,MODEL+32);
    effects=models=points=sockets=clips=props=children=0;
    target=FC_ACTOR_NONE;
}

int main(void) {
    reset();
    fc_set_u32(OWNER+224,MODEL);
    assert(fc_attach_player_proxy(OWNER)==CHILD);
    assert(effects==1 && models==1 && sockets==1 && points==1 && clips==1);
    assert(fc_get_u32(CHILD+PC_PROXY_OWNER)==OWNER);
    assert(fc_get_u16(CHILD+PC_ACTOR_MAX_HEALTH)==29);
    assert(fc_get_u8(CHILD+PC_ACTOR_ROUTE_FIRST)==9);
    assert(fc_get_u8(CHILD+PC_ACTOR_BYTE_35)==0);
    assert(fc_get_u8(CHILD+PC_ACTOR_MODEL+PC_SHAPE_DRAW_FLAGS)==0x31);

    reset();
    fc_set_u8(DEFINITION+PC_OWNER_DEF_PART_FLAGS,FC_HINGE_FIXED_YAW|FC_HINGE_BY_SPEED);
    fc_set_u16(DEFINITION+PC_OWNER_DEF_HEADING,(uint16_t)-20);
    assert(fc_create_part(OWNER,DEFINITION,0,SLOT,0)==CHILD);
    assert(effects==1 && models==1 && sockets==1 && points==1 && clips==1);
    assert(fc_get_u16(CHILD+PC_HINGE_HOME)==53 && fc_get_u16(CHILD+PC_HINGE_YAW)==53);
    assert(fc_get_u16(CHILD+PC_HINGE_FLAGS)&FC_HINGE_LIMIT_YAW);
    assert(fc_get_u32(CHILD+PC_HINGE_PARENT)==OWNER && fc_get_u32(CHILD+PC_ACTOR_X)==102);
    assert(fc_get_u32(CHILD+PC_HINGE_WEAPON)==0xabcdef);
    assert(fc_get_u32(CHILD+PC_ACTOR_EVENT_SCRIPT)==101);
    assert(fc_get_u8(CHILD+PC_ACTOR_ROUTE_FIRST)==7 && fc_get_u8(CHILD+PC_ACTOR_DAMAGE_KIND)==10);
    assert(!(fc_get_u32(CHILD+PC_ACTOR_FLAGS)&0x80002000));

    reset();
    fc_set_u8(DEFINITION+PC_OWNER_DEF_PART_FLAGS+3,FC_HINGE_NO_WEAPON);
    fc_set_u8(DEFINITION+PC_SQUAD_DEF_BANDS+3,17);
    assert(fc_create_part(OWNER,DEFINITION,3,0,1)==CHILD);
    assert(!models && !points && !clips);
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
    assert(fc_get_u32(CHILD+PC_ACTOR_Y)==28 && fc_get_u32(CHILD+PC_ACTOR_BASIS)==123);
    assert(fc_get_u32(CHILD+PC_LINKED_PARENT)==0 && clips==1 && points==1);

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
    assert(fc_get_u32(CHILD+PC_ACTOR_Y)==40 && fc_get_u32(CHILD+PC_ACTOR_BASIS+8)==0u-5);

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
    assert(fc_get_u8(CHILD+PC_ACTOR_CLASS)==FC_CLASS_SQUAD && models==1 && effects==1);
    assert(fc_get_u32(CHILD+PC_ACTOR_X)==0x76543210 && fc_get_u32(CHILD+PC_ACTOR_REMAINS)==MODEL);
    assert(fc_get_u32(CHILD+PC_ACTOR_HIT_SCRIPT)==23 && fc_get_u32(CHILD+PC_ACTOR_RETIRE_SCRIPT)==47);
    assert(fc_get_u32(CHILD+PC_ACTOR_EVENT_SCRIPT)==72);
    return 0;
}
