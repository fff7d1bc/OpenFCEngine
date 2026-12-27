/* Compare the three projectile families at launch. Sampling camera,
   model, owner and target at different times matters to a live shot. */
#include <assert.h>
#include <string.h>
#include "gameplay/actors/actor_factory.h"
#include "gameplay/actors/rewrite_linkstate.h"
#include "gameplay/weapons/native_field.h"
#include "gameplay/weapons/native_projectile.h"
#include "gameplay/weapons/projectile_launch.h"
#include "gameplay/weapons/rewrite_dispatch_layout.h"
#include "gameplay/weapons/rewrite_field_layout.h"
#include "math/native_rng.h"
#include "math/normal_table.h"
#include "platform/records.h"
#include "rendering/models/animation.h"
#include "rendering/models/native_packed.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/view/camera.h"

enum {
    SOURCE=0x10000,TARGET=0x10200,CHILD=0x10400,MODEL=0x10600,
    BOXES=0x10700,PLAYER=0x10800,AMOUNT=0x10901,SLOT=0x10a00,
    CAMERA=0x511f48,VIEW=0x10b00
};
static _Alignas(uint32_t) uint8_t arena[65536],tables[65536],world[65536],session[65536];
static uint16_t roots[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={arena,sizeof arena},[2]={(uint8_t *)roots,sizeof roots},
    [0x48]={tables,sizeof tables},[0x4a]={world,sizeof world},[0x51]={session,sizeof session}
};
static uint32_t position[]={0x12300,0x45600,0x78900},direction[]={0,0,65536};
static unsigned draws,cameras,clips,centers;
static int override;

uint32_t fc_random_primary(void) {
    ++draws;
    if (override) {
        fc_set_u32(TARGET+PC_ACTOR_ID,UINT32_MAX);
        direction[0]=201;
    }
    return 0x321f;
}
void fc_select_camera(uint32_t slot) {
    assert(slot==UINT32_MAX);
    fc_set_u32(CAMERA,VIEW);
    ++cameras;
}
void fc_clip_initialize(uint32_t header,uint32_t state,int forward,uint32_t index) {
    assert(header==0xcafe && state==CHILD+PC_FLIGHT_ANIM && forward && !index);
    if (override) fc_set_u32(SOURCE+PC_ACTOR_ID,0);
    clips++;
}
void fc_initialize_model(uint32_t view,uint32_t model,uint32_t flags) {
    assert(view==CHILD+PC_ACTOR_MODEL && model==MODEL && !flags);
    fc_set_u32(view,MODEL);
}
void fc_model_point(const void *pose,const void *point,void *out) {
    assert(pose==fc_game_pointer(CHILD+PC_ACTOR_BASIS));
    assert(point==fc_game_pointer(BOXES+PC_BOX_FIRST));
    assert(out==fc_game_pointer(CHILD+PC_ACTOR_BOUND_CENTER));
    ++centers;
}

void fc_initialize_local_actor(uint32_t actor,const FcActorRequest *request) {
    assert(actor==CHILD);
    const FcActorSeed *seed=&request->seed;
    assert(seed->number==0xc013 && seed->team==5 && seed->group==6);
    assert(request->target==fc_constructed_handler(seed->kind));
    assert(!seed->bands);
    fc_set_u16(actor+PC_ACTOR_HEALTH,seed->health);
    fc_set_u32(actor+PC_ACTOR_FLAGS,seed->flags);
    for (unsigned i=0;i<3;i++) fc_set_u32(actor+PC_ACTOR_X+4*i,seed->position[i]);
}
uint32_t fc_create_local_actor(const FcActorRequest *request) {
    assert(fc_get_u32(CAMERA)==VIEW+32);
    memset(fc_game_pointer(CHILD),0,256);
    switch (request->target) {
    case FC_ACTOR_SHOT: fc_initialize_shot(CHILD,request); break;
    case FC_ACTOR_SPLIT: fc_initialize_split(CHILD,request); break;
    case FC_ACTOR_MINE: fc_initialize_mine(CHILD,request); break;
    default: assert(0);
    }
    return CHILD;
}

static void setup(void) {
    for (unsigned i=0;i<65536;i++) roots[i]=16384+(i%1024);
    for (unsigned i=0;i<=1024;i++) fc_set_u16(0x48b8c8+2*i,i*63);
    for (int i=-18;i<18;i++) fc_set_u32(0x48c110+4*i,i*16384u);
    fc_set_u32(PC_NORM_TABLE,0x20000);
    fc_set_u32(CAMERA,VIEW+32);
    fc_set_u32(SOURCE+PC_ACTOR_ID,0x94);
    fc_set_u32(SOURCE+PC_ACTOR_PLAYER,PLAYER);
    fc_set_u8(PLAYER+0xac,255);
    fc_set_u16(SOURCE+PC_ACTOR_NUMBER,19);
    fc_set_u8(SOURCE+PC_ACTOR_CLASS,FC_CLASS_PLAYER_PROXY);
    fc_set_u8(SOURCE+PC_ACTOR_TEAM,5);
    fc_set_u8(SOURCE+PC_ACTOR_GROUP,6);
    fc_set_u32(SOURCE+PC_ACTOR_FLAGS,256);
    fc_set_u32(SOURCE+PC_ACTOR_BOUND_CENTER,777);
    fc_set_u32(TARGET+PC_ACTOR_ID,45);
    fc_set_u32(SLOT,SLOT+4);
    fc_set_u32(SLOT+4,MODEL);
    fc_set_u32(MODEL+16,0xcafe);
    fc_set_u32(MODEL+PC_MODEL_CONTACT_BOXES,BOXES);
    fc_set_u16(BOXES+20,-7);
    fc_set_u16(AMOUNT,0x8123);
    fc_set_u16(AMOUNT+2,0xfe00);
    fc_set_u16(AMOUNT+4,300);
    fc_set_u16(AMOUNT+6,-9);
    fc_set_u16(AMOUNT+8,45);
    fc_set_u16(AMOUNT+10,100);
    fc_set_u16(AMOUNT+12,64);
    fc_set_u8(AMOUNT+14,6);
    fc_set_u8(AMOUNT+18,7);
}

int main(void) {
    setup();
    FcShotLaunch shot={
        .spec=fc_shot_spec(AMOUNT),.model=MODEL,.source=SOURCE,.target=TARGET,
        .position=position,.direction=direction,.flags=8192,.options=55,
        .operand=0xffff,.selector=71,.subtype=19,.effect=18
    };
    assert(fc_launch_shot(&shot)==CHILD && draws==1 && clips==1 && centers==1);
    assert(fc_get_u32(CHILD+PC_FLIGHT_SOURCE_ID)==0x94 && fc_get_u32(CHILD+PC_FLIGHT_TARGET_ID)==45);
    assert(fc_get_u32(CHILD+PC_FLIGHT_MODE)==FC_GUIDANCE_RISE);
    assert(fc_get_u16(CHILD+PC_FLIGHT_SPIN)==0x21f);
    assert(fc_get_u16(CHILD+PC_FLIGHT_SPAWN_Z)==0x789);
    assert(fc_get_u32(CHILD+PC_FLIGHT_SPEED)==-18u);
    assert(fc_get_u16(CHILD+PC_FLIGHT_BLAST)==0xffe0);
    assert(fc_get_u32(CHILD+PC_ACTOR_FLAGS)==0x84010a);
    assert(fc_get_u8(CHILD+PC_FLIGHT_CHILD_EFFECT)==18 && fc_get_u32(CHILD+PC_FLIGHT_OPTIONS)==55);
    override=1;
    shot.subtype=FC_PROJECTILE_FIELD;
    assert(fc_launch_shot(&shot)==CHILD && draws==2 && clips==2);
    assert(!fc_get_u32(CHILD+PC_FLIGHT_SOURCE) && !fc_get_u32(CHILD+PC_FLIGHT_TARGET));
    assert(fc_get_u32(CHILD+PC_FLIGHT_TARGET_ID)==UINT32_MAX);
    assert(fc_get_u16(CHILD+PC_ACTOR_HEALTH)==0x246 && fc_get_u32(CHILD+PC_FLIGHT_DIRECTION)==201);
    override=0;

    FcFieldLaunch launch={AMOUNT,SLOT,SOURCE,0,position};
    fc_set_u32(SOURCE+PC_ACTOR_ID,22);
    assert(fc_launch_burst(&launch)==CHILD && draws==2);
    assert(fc_get_u16(CHILD+PC_MINE_RADIUS)==300 && fc_get_u32(CHILD+PC_MINE_REMAINING)==64);
    assert(fc_get_u32(CHILD+PC_MINE_MODE)==UINT32_MAX && fc_get_u32(CHILD+PC_MINE_GRAVITY)==65536);
    assert(fc_get_u32(CHILD+PC_MOTION_DIRECTION+8)==65536);
    assert(fc_launch_mine(&launch,direction,1)==CHILD && draws==3);
    assert(fc_get_u32(CHILD+PC_FIELD_VX)==201 && !fc_get_u16(CHILD+PC_MINE_RADIUS));
    assert(fc_get_u32(CHILD+PC_MINE_REMAINING)==95 && fc_get_u32(CHILD+PC_MINE_MODE)==7);
    fc_set_u32(SOURCE+PC_MOTION_SPEED,256);
    fc_set_u32(SOURCE+PC_MOTION_DIRECTION+4,65536);
    assert(fc_launch_mine(&launch,NULL,0)==CHILD && draws==4);
    assert(fc_get_u32(CHILD+PC_FIELD_VY)==65536 && !fc_get_u32(CHILD+PC_FIELD_VX));

    uint32_t target[3]={10,20,30};
    assert(fc_launch_split(&launch,TARGET,target,FC_SPLIT_PARENT,9)==CHILD);
    assert(position[1]==0x45600-7*16 && fc_get_u32(CHILD+PC_ACTOR_Y)==position[1]);
    assert(fc_get_u8(CHILD+PC_SPLIT_EFFECT)==9 && fc_get_u32(CHILD+PC_SPLIT_SOURCE_CENTER)==777);
    assert(fc_get_u32(CHILD+PC_ACTOR_FLAGS)&0x200000);
    assert(fc_launch_split(&launch,0,NULL,0,0)==CHILD);
    assert(position[1]==0x45600-7*16 && !fc_get_u32(CHILD+PC_FIELD_VY));
    assert(!fc_get_u8(CHILD+PC_SPLIT_SUBTYPE) && !fc_get_u8(CHILD+PC_SPLIT_EFFECT));
    assert(fc_launch_debris(MODEL,position,SOURCE)==CHILD && cameras==1 && draws==5);
    assert(fc_get_u16(CHILD+PC_ACTOR_HEALTH)==1 && !fc_get_u8(CHILD+PC_SPLIT_SUBTYPE));
    assert(fc_get_u32(CHILD+PC_SPLIT_GRAVITY)==0xa000 && centers==8 && clips==2);
    uint32_t out[3];
    fc_lead_point(position,out,1024,0x400000,target,direction,110);
    fc_lead_point(position,target,1024,0x400000,target,direction,110);
    assert(!memcmp(out,target,sizeof out));
    return 0;
}
