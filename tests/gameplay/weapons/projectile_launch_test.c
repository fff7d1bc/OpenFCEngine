/* Compare the three projectile families at launch. Sampling camera,
   model, owner and target at different times matters to a live shot. */
#include <assert.h>
#include <string.h>
#include "gameplay/actors/actor_factory.h"
#include "rendering/effects/actor_effects.h"
#include "gameplay/weapons/impact.h"
#include "projectile_requests.h"
#include "gameplay/weapons/rewrite_dispatch_layout.h"
#include "gameplay/weapons/rewrite_field_layout.h"
#include "math/native_rng.h"
#include "math/normal_table.h"
#include "platform/records.h"
#include "rendering/models/animation.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/view/camera.h"

enum {
    SOURCE=0x10000,TARGET=0x10200,MODEL=0x10600,
    BOXES=0x10700,PLAYER=0x10800,AMOUNT=0x10901,SLOT=0x10a00,
    CAMERA=0x511f48,VIEW=0x10b00
};
static _Alignas(uint32_t) uint8_t arena[65536],tables[65536],world[65536],session[65536];
static uint16_t roots[65536];
static uint8_t roster[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={arena,sizeof arena},[2]={(uint8_t *)roots,sizeof roots},
    [0x48]={tables,sizeof tables},[0x4a]={world,sizeof world},[0x50]={roster,sizeof roster},[0x51]={session,sizeof session}
};
static uint32_t position[]={0x12300,0x45600,0x78900},direction[]={0,0,65536};
static uint32_t CHILD;
static unsigned draws,cameras,clips,centers;
static int override;

static uint32_t draw(void) {
    if (fc_get_u32(CAMERA)==VIEW) ++cameras;
    ++draws;
    if (override) {
        fc_set_u32(TARGET+PC_ACTOR_ID,UINT32_MAX);
        direction[0]=201;
    }
    return 0x321f;
}
void fc_clip_initialize(uint32_t header,uint32_t state,int forward,uint32_t index) {
    assert(header==0xcafe && state==CHILD+PC_FLIGHT_ANIM && forward && !index);
    if (override) fc_set_u32(SOURCE+PC_ACTOR_ID,0);
    clips++;
}
/* Compare against an independently evaluated model point. Keep the
   local coordinates distinct from the shape origin. */
static void check_center(void) {
    assert(fc_get_u32(CHILD+PC_ACTOR_MODEL)==MODEL);
    for (unsigned i=0;i<3;i++) {
        uint32_t total=0;
        for (unsigned j=0;j<3;j++)
            total+=fc_get_u32(CHILD+PC_ACTOR_BASIS+12*j+4*i)*
                   (uint32_t)(int16_t)fc_get_u16(BOXES+PC_BOX_FIRST+2*j);
        int32_t value=(int32_t)total;
        int32_t delta=value/4096-(value%4096<0);
        assert(fc_get_u32(CHILD+PC_ACTOR_BOUND_CENTER+4*i)==
               fc_get_u32(CHILD+PC_ACTOR_X+4*i)+(uint32_t)delta);
    }
    ++centers;
}

/* Observe the live record after common initialization and before
   any projectile-specific updates to its health, flags or position. */
void fc_queue_actor_effect(uint32_t actor) {
    assert(actor==CHILD && fc_get_u32(CHILD+PC_ACTOR_ID)==centers+1);
    assert(fc_get_u32(actor+PC_ACTOR_METHOD)==fc_constructed_handler(fc_get_u8(actor+PC_ACTOR_CLASS)));
    assert(fc_get_u16(actor+PC_ACTOR_NUMBER)==0xc013);
    assert(fc_get_u8(actor+PC_ACTOR_TEAM)==5 && fc_get_u8(actor+PC_ACTOR_GROUP)==6);
    assert(!fc_get_u8(actor+PC_ACTOR_BANDS));
}
uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {
    assert(kind==3 && (bytes==PC_FLIGHT_BYTES || bytes==PC_MINE_BYTES));
    assert(fc_get_u32(CAMERA)==VIEW+32);
    CHILD=0x14000+256*centers;
    memset(fc_game_pointer(CHILD),0,256);
    return CHILD;
}
static void setup(void) {
    for (unsigned i=0;i<65536;i++) roots[i]=16384+(i%1024);
    for (unsigned i=0;i<=1024;i++) fc_set_u16(0x48b8c8+2*i,i*63);
    for (int i=-18;i<18;i++) fc_set_u32(0x48c110+4*i,i*16384u);
    fc_set_u32(PC_NORM_TABLE,0x20000);
    fc_set_u32(CAMERA,VIEW+32);
    fc_set_u32(0x4a1d44,VIEW);
    fc_set_u32(VIEW+136,UINT32_MAX);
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
    fc_set_u16(BOXES+8,15);
    fc_set_u16(BOXES+10,-19);
    fc_set_u16(BOXES+12,27);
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
    fc_test_projectile_hooks(NULL,draw,NULL);
    uint32_t child;
    FcShotLaunch shot={
        .spec=fc_test_shot_spec(AMOUNT),.model=MODEL,.source=SOURCE,.target=TARGET,
        .position=position,.direction=direction,.flags=8192,.options=55,
        .operand=0xffff,.selector=71,.subtype=19,.effect=18
    };
    child=fc_test_launch_shot(&shot);
    check_center();
    assert(child==CHILD && draws==1 && clips==1 && centers==1);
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
    child=fc_test_launch_shot(&shot);
    check_center();
    assert(child==CHILD && draws==2 && clips==2);
    assert(!fc_get_u32(CHILD+PC_FLIGHT_SOURCE) && !fc_get_u32(CHILD+PC_FLIGHT_TARGET));
    assert(fc_get_u32(CHILD+PC_FLIGHT_TARGET_ID)==UINT32_MAX);
    assert(fc_get_u16(CHILD+PC_ACTOR_HEALTH)==0x246 && fc_get_u32(CHILD+PC_FLIGHT_DIRECTION)==201);
    override=0;

    FcFieldLaunch launch={AMOUNT,SLOT,SOURCE,0,position};
    fc_set_u32(SOURCE+PC_ACTOR_ID,22);
    child=fc_test_launch_field(&launch,0,0,NULL,0,0);
    check_center();
    assert(child==CHILD && draws==2);
    assert(fc_get_u16(CHILD+PC_MINE_RADIUS)==300 && fc_get_u32(CHILD+PC_MINE_REMAINING)==64);
    assert(fc_get_u32(CHILD+PC_MINE_MODE)==UINT32_MAX && fc_get_u32(CHILD+PC_MINE_GRAVITY)==65536);
    assert(fc_get_u32(CHILD+PC_MOTION_DIRECTION+8)==65536);
    child=fc_test_launch_field(&launch,2,0,direction,0,0);
    check_center();
    assert(child==CHILD && draws==3);
    assert(fc_get_u32(CHILD+PC_FIELD_VX)==201 && !fc_get_u16(CHILD+PC_MINE_RADIUS));
    assert(fc_get_u32(CHILD+PC_MINE_REMAINING)==95 && fc_get_u32(CHILD+PC_MINE_MODE)==7);
    fc_set_u32(SOURCE+PC_MOTION_SPEED,256);
    fc_set_u32(SOURCE+PC_MOTION_DIRECTION+4,65536);
    child=fc_test_launch_field(&launch,1,0,NULL,0,0);
    check_center();
    assert(child==CHILD && draws==4);
    assert(fc_get_u32(CHILD+PC_FIELD_VY)==65536 && !fc_get_u32(CHILD+PC_FIELD_VX));

    uint32_t target[3]={10,20,30};
    child=fc_test_launch_field(&launch,3,TARGET,target,FC_SPLIT_PARENT,9);
    check_center();
    assert(child==CHILD);
    assert(position[1]==0x45600-7*16 && fc_get_u32(CHILD+PC_ACTOR_Y)==position[1]);
    assert(fc_get_u8(CHILD+PC_SPLIT_EFFECT)==9 && fc_get_u32(CHILD+PC_SPLIT_SOURCE_CENTER)==777);
    assert(fc_get_u32(CHILD+PC_ACTOR_FLAGS)&0x200000);
    child=fc_test_launch_field(&launch,3,0,NULL,0,0);
    check_center();
    assert(child==CHILD);
    assert(position[1]==0x45600-7*16 && !fc_get_u32(CHILD+PC_FIELD_VY));
    assert(!fc_get_u8(CHILD+PC_SPLIT_SUBTYPE) && !fc_get_u8(CHILD+PC_SPLIT_EFFECT));
    child=fc_test_launch_debris(MODEL,position,SOURCE);
    check_center();
    assert(child==CHILD && cameras==1 && draws==5);
    assert(fc_get_u16(CHILD+PC_ACTOR_HEALTH)==1 && !fc_get_u8(CHILD+PC_SPLIT_SUBTYPE));
    assert(fc_get_u32(CHILD+PC_SPLIT_GRAVITY)==0xa000 && centers==8 && clips==2);
    uint32_t first=fc_get_u32(PC_ACTOR_HEAD);
    for (unsigned i=0;i<8;i++) {
        assert(first==0x14000+256*i);
        first=fc_get_u32(first+PC_ACTOR_NEXT);
    }
    assert(!first);
    uint32_t out[3];
    fc_lead_point(position,out,1024,0x400000,target,direction,110);
    fc_lead_point(position,target,1024,0x400000,target,direction,110);
    assert(!memcmp(out,target,sizeof out));
    return 0;
}
