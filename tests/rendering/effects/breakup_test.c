/* A two-part mesh has three commands, one of which crosses the seam.
   Both animated pieces must settle before the actor retires. */
#include "rendering/effects/breakup.h"
#include "rendering/effects/effect_request.h"
#include "rendering/effects/native_generation.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/rewrite_modelsvc_pose.h"
#include "gameplay/actors/actor_factory.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/physics/floor.h"
#include "resources/game_pool.h"
#include "math/native_rng.h"
#include "math/normal_table.h"
#include "platform/records.h"
#include <assert.h>

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static uint32_t arena[0x520000/4];
enum {
    ACTOR=0x1000, CHILD=0x2000, OWNER=0x3000, LINK=0x4000, MODEL=0x5000,
    PARTS=0x6000, COMMANDS=0x7000, MOTION=0x8000, STATE=0x9000, DEF=0xa000
};
static unsigned draws,retired,released,painted,uv,emitted,spawned;
static int fail;

uint32_t fc_random_primary(void) { return ++draws*32; }
uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {
    if (kind==1) {
        assert(bytes==28);
        return fail?0:STATE;
    }
    assert(kind==3 && bytes==240);
    return MOTION;
}
void fc_pool_free(uint32_t part) { assert(part==MOTION); ++released; }
void fc_retire_actor(uint32_t actor) { assert(actor==CHILD); ++retired; }
void fc_set_model_uv(uint32_t u,uint32_t v) {
    if (!uv) assert(u==8 && v==7);
    else assert(!u && !v);
    ++uv;
}
void fc_draw_model_pieces(uint32_t model,uint32_t selector,uint32_t motion,uint32_t selection) {
    assert(model==CHILD+40 && selector==255 && motion==MOTION && selection==CHILD+168);
    assert(uv==1 && fc_get_u32(selection)==10);
    ++painted;
}
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(!normal && !material && !support && point==fc_game_pointer(CHILD+92));
    return point[1]-33;
}
uint32_t fc_create_local_actor(const FcActorRequest *request) {
    assert(request->target==FC_ACTOR_BREAKUP && request->breakup->source==ACTOR);
    assert(fc_model_breakup_method(fc_actor_message(1,0,0,0))==204);
    assert(!fc_model_breakup_method(fc_init_message(CHILD,request)));
    return CHILD;
}
uint32_t fc_spawn_effect(uint32_t link,uint32_t parent,uint32_t code,const void *overrides,uint32_t bank) {
    assert(link==LINK && !parent && code==16 && !overrides && bank==1);
    assert(!fc_get_u16(OWNER+22) && !fc_get_u32(OWNER+132));
    ++spawned;
    return 0;
}
int fc_emit_fragments(uint32_t owner,const void *overrides) {
    assert(owner==OWNER && !overrides && !(fc_get_u8(owner+123)&24));
    ++emitted;
    return 1;
}

static void model(void) {
    for (unsigned i=0;i<9;i+=4) fc_set_u32(PC_MODEL_IDENTITY+4*i,65536);
    fc_set_u32(PC_NORM_TABLE,0x10000);
    fc_set_u32(ACTOR+40,MODEL);
    fc_set_u16(ACTOR+20,29);
    fc_set_u8(ACTOR+146,8);
    fc_set_u8(ACTOR+147,7);
    fc_set_u32(MODEL+12,PC_MODEL_ARTICULATED);
    fc_set_u32(MODEL+20,PARTS);
    fc_set_u32(MODEL+36,COMMANDS);
    for (unsigned i=0;i<2;i++) {
        uint32_t part=PARTS+20*i;
        fc_set_u8(part,i+1);
        fc_set_u8(part+3,4*i);
        fc_set_u8(part+4,4);
        fc_set_u8(part+7,i?191:63);
    }
    fc_set_u32(COMMANDS,3);
    const uint8_t vertices[3][4]={{0,1,2,7},{0,1,2,7},{4,5,6,7}};
    for (unsigned i=0;i<3;i++) {
        uint32_t cmd=COMMANDS+4+12*i;
        fc_set_u32(cmd,(i?4u:3u)<<8);
        for (unsigned j=0;j<4;j++) fc_set_u8(cmd+4+j,vertices[i][j]);
    }
    fc_set_u32(OWNER+28,LINK);
    fc_set_u32(OWNER+32,DEF);
    fc_set_u32(LINK+4,ACTOR);
    fc_set_u32(LINK+52,ACTOR+40);
    fc_set_u8(OWNER+123,16);
    fc_set_u8(OWNER+124,100);
    fc_set_u16(OWNER+118,0);
    fc_set_u16(OWNER+120,4096);
}

static void components(void) {
    assert(fc_start_fragments(OWNER,NULL));
    assert(draws==6 && !retired && !emitted);
    assert(fc_get_u16(CHILD+20)==(29|0x800) && fc_get_u8(CHILD+22)==4);
    assert(fc_get_u16(OWNER+12)==300 && fc_get_u16(OWNER+22)==300);
    assert(fc_get_u8(CHILD+161)==2 && fc_get_u8(CHILD+162)==2);
    assert((int16_t)fc_get_u16(CHILD+164)==-5);
    assert(fc_get_u8(MOTION+18)==2 && fc_get_u8(MOTION+19)==2);
    assert(fc_get_u8(MOTION+38)==8 && fc_get_u8(MOTION+39)==8);
    fc_model_breakup_method(fc_actor_message(FC_ACTOR_DRAW_METHOD,CHILD,0,0));
    assert(painted==1 && uv==2);
    fc_set_u16(MOTION+2,(uint16_t)-6);
    fc_model_breakup_method(fc_actor_message(FC_ACTOR_TICK_METHOD,CHILD,8,0));
    assert(!retired && fc_get_u32(CHILD+168)==8 && fc_get_u8(CHILD+161)==1);
    fc_set_u16(MOTION+22,(uint16_t)-6);
    fc_model_breakup_method(fc_actor_message(FC_ACTOR_TICK_METHOD,CHILD,8,0));
    assert(retired==1 && !fc_get_u32(CHILD+168) && !fc_get_u8(CHILD+161));
    fc_model_breakup_method(fc_actor_message(FC_ACTOR_RELEASE_METHOD,CHILD,0,0));
    assert(released==1);
}

static void model_or_faces(void) {
    fc_set_u8(LINK+56,1);
    assert(fc_start_fragments(OWNER,NULL) && emitted==1);
    fc_set_u8(OWNER+123,24);
    fc_set_u8(OWNER+101,16);
    fc_set_u8(OWNER+16,2);
    fc_set_u32(DEF+32,1);
    fc_set_u16(OWNER+22,79);
    fail=1;
    assert(!fc_start_fragments(OWNER,NULL) && !spawned && draws==6);
    fail=0;
    uint32_t placement[19]={0};
    ((uint8_t *)placement)[73]=2;
    placement[1]=8192;
    placement[2]=0u-8192;
    placement[16]=32;
    fc_set_u16(OWNER+26,FC_FRAGMENT_REVERSE);
    assert(fc_start_fragments(OWNER,placement) && spawned==1);
    assert(fc_get_u32(OWNER+128)==STATE && fc_get_u16(STATE+24)==79);
    assert(fc_get_u16(STATE+8)==256 && fc_get_u16(STATE+10)==288);
    assert((int32_t)fc_get_u32(STATE+12)==-512 && fc_get_u32(STATE+16)==512);
    assert(draws==9);
}
int main(void) {
    for (unsigned i=0;i<sizeof arena/65536;i++)
        fc_record_pages[i]=(FcRecordPage){(uint8_t*)arena+65536*i,sizeof arena-65536*i};
    model();
    components();
    model_or_faces();
    return 0;
}
