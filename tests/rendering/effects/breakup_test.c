/* A two-part mesh has three commands, one of which crosses the seam.
   Both animated pieces must settle before the actor retires. */
#include "rendering/effects/fragment_internal.h"
#include "fragment_queries.h"
#include "rendering/effects/effect_request.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "rendering/models/rewrite_model_layout.h"
#include "gameplay/actors/actor_factory.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "terrain_queries.h"
#include <stdlib.h>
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
static unsigned draws,released,painted,uv,spawned;
static int fail;

uint32_t fc_random_primary(void) { return ++draws*32; }
uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {
    if (kind==1) {
        assert(bytes==28);
        return fail?0:STATE;
    }
    if (kind==3 && bytes==204) return CHILD;
    assert(kind==3 && bytes==240);
    return MOTION;
}
void fc_pool_free(uint32_t part) { assert(part==MOTION); ++released; }
int fc_arena_crowded(void) { return 0; }
uint32_t fc_attach_effect(uint32_t a,uint32_t b,uint32_t c,const void *d,uint32_t e,int f) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; abort();
}
uint32_t fc_run_expression(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    (void)a;(void)b;(void)c;(void)d; abort();
}
void fc_stop_actor_sound(int index) { (void)index; abort(); }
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
static uint32_t floor_at(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(!normal && !material && !support && point[1]==fc_get_u32(CHILD+96));
    return point[1]-33;
}
uint32_t fc_spawn_effect(uint32_t link,uint32_t parent,uint32_t code,const void *overrides,uint32_t bank) {
    assert(link==LINK && !parent && code==16 && !overrides && bank==1);
    assert(!fc_get_u16(OWNER+22) && !fc_get_u32(OWNER+132));
    ++spawned;
    return 0;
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
    assert(draws==6 && fc_get_u32(CHILD+8));
    assert(fc_get_u32(0x50e400)==CHILD && fc_get_u32(CHILD+4)==FC_ACTOR_BREAKUP);
    assert(fc_model_breakup_method(fc_actor_message(1,0,0,0))==204);
    assert(fc_model_breakup_method(fc_actor_message(16,CHILD,0,0))==1);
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
    assert(fc_get_u32(CHILD+8) && fc_get_u32(CHILD+168)==8 && fc_get_u8(CHILD+161)==1);
    fc_set_u16(MOTION+22,(uint16_t)-6);
    fc_model_breakup_method(fc_actor_message(FC_ACTOR_TICK_METHOD,CHILD,8,0));
    assert(!fc_get_u32(CHILD+8) && !fc_get_u32(CHILD+168) && !fc_get_u8(CHILD+161));
    fc_model_breakup_method(fc_actor_message(FC_ACTOR_RELEASE_METHOD,CHILD,0,0));
    assert(released==1);
}

static void model_or_faces(void) {
    fc_set_u8(LINK+56,1);
    /* A non-actor link falls through to loose faces. No free nodes. */
    assert(!fc_start_fragments(OWNER,NULL) && !(fc_get_u8(OWNER+123)&24));
    assert(draws==7 && (fc_get_u8(OWNER+15)&1));
    fc_set_u8(OWNER+123,24);
    fc_set_u8(OWNER+101,16);
    fc_set_u8(OWNER+16,2);
    fc_set_u32(DEF+32,1);
    fc_set_u16(OWNER+22,79);
    fail=1;
    assert(!fc_start_fragments(OWNER,NULL) && !spawned && draws==7);
    fail=0;
    uint32_t placement[19]={0};
    ((uint8_t *)placement)[73]=2;
    placement[1]=8192;
    placement[2]=0u-8192;
    placement[16]=32;
    fc_set_u16(OWNER+26,0x400);
    assert(fc_start_fragments(OWNER,placement) && spawned==1);
    assert(fc_get_u32(OWNER+128)==STATE && fc_get_u16(STATE+24)==79);
    assert(fc_get_u16(STATE+8)==288 && fc_get_u16(STATE+10)==320);
    assert((int32_t)fc_get_u32(STATE+12)==-512 && fc_get_u32(STATE+16)==512);
    assert(draws==10);
}
int main(void) {
    for (unsigned i=0;i<sizeof arena/65536;i++)
        fc_record_pages[i]=(FcRecordPage){(uint8_t*)arena+65536*i,sizeof arena-65536*i};
    fc_test_terrain(floor_at,NULL,NULL,NULL);
    model();
    components();
    model_or_faces();
    return 0;
}
