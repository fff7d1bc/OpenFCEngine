/* Exercise the mission queue and in-place bindings with synthetic records. */
#include "record_setup.h"
#include "resources/mission_catalogue.h"
#include "resources/game_pool.h"
#include "resources/descriptor_list.h"
#include "resources/game_stream.h"
#include "platform/records.h"
#include "gameplay/physics/floor.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_actor_order.h"
#include "gameplay/ai/rewrite_route_layout.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/missions/native_missionlife.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "math/native_rng.h"
#include <assert.h>

static uint32_t incoming[4];
static unsigned cursor;
uint32_t fc_poll_resource(int parse) {
    if (parse) cursor=0;
    assert(cursor<4);
    return incoming[cursor++];
}
uint32_t fc_ranked_floor(const volatile uint32_t point[3],int32_t rank) {
    assert(point[0]==-256u && point[2]==768 && rank==-2);
    return -640u;
}

static uint32_t descriptor(uint32_t type,uint32_t id,uint32_t length) {
    uint32_t item=fc_pool_alloc(64+length,2);
    assert(item);
    memset(fc_game_pointer(item),0,64+length);
    fc_set_u32(item,item+64);
    fc_set_u32(item+PC_RESOURCE_TAG,type);
    fc_set_u32(item+PC_RESOURCE_ID,id);
    fc_set_u32(item+32,length);
    return item;
}

static void queue(void) {
    fc_reset_resource_queue();
    uint32_t first=descriptor(MS_CCTR,1,0),later=descriptor(MS_CDCS,2,12);
    incoming[0]=first;
    incoming[1]=later;
    fc_set_u32(later+72,5);
    fc_set_u32(PC_PHASE,FC_PHASE_LOADING);
    fc_set_u32(PC_RPNS_BASE,80);
    fc_poll_resource_queue();
    assert(cursor==3 && fc_get_u32(first+PC_RESOURCE_NEXT)==later);
    assert(fc_get_u32(later+PC_RESOURCE_PREVIOUS)==first);
    assert(fc_take_resource()==first);
    assert(fc_get_u32(first+PC_RESOURCE_OFFSETS)==80);
    fc_pool_free(first);
    fc_set_u32(PC_PHASE,FC_PHASE_PLAY);
    assert(!fc_take_resource() && !fc_get_u32(later+PC_RESOURCE_OFFSETS));
    incoming[0]=descriptor(MS_CDCS,2,12);
    incoming[1]=0;
    fc_poll_resource_queue();
    assert(fc_get_u32(later+PC_RESOURCE_NEXT)==incoming[0]);
    fc_set_u32(PC_PHASE,FC_PHASE_OUTRO);
    fc_set_u32(PC_RPNS_BASE,320);
    assert(fc_take_resource()==later);
    for (unsigned i=0;i<3;i++) assert(fc_get_u32(pc_resource_offset_slot(later,i))==320);
    fc_load_sprite_sequence(later);
    assert(fc_take_resource()==incoming[0]);
    fc_load_sprite_sequence(incoming[0]);
    assert(fc_get_u32(PC_SPRITE_BITMAPS)==later+72 && fc_get_u32(PC_SPRITE_TYPE_COUNT)==5);
    assert(!fc_take_resource() && fc_get_u32(PC_DESCRIPTOR_TAIL)==later);
}

static void graph(void) {
    uint32_t item=descriptor(MS_CNET,45,40);
    uint32_t graph=item+76,node=pc_route_node(graph,0),next=pc_route_node(graph,1);
    fc_set_u16(graph+PC_ROUTE_COUNT,2);
    fc_set_u16(node+PC_FILE_NODE_X,-1);
    fc_set_u16(node+PC_FILE_NODE_Z,3);
    fc_set_u16(node+PC_FILE_NODE_HEIGHT,1);
    fc_set_u8(node+PC_NODE_TAIL,0xaf);
    fc_set_u16(next+PC_FILE_NODE_HEIGHT,37);
    fc_load_route_graph(item);
    assert(fc_get_u32(PC_GRAPH_COUNT)==1 && fc_get_u32(PC_GRAPH_TABLE)==graph);
    assert((int16_t)fc_get_u16(node+PC_NODE_X)==-1 && fc_get_u16(node+PC_NODE_Z)==3);
    assert((int16_t)fc_get_u16(node+PC_NODE_Y)==-3 && fc_get_u8(node+PC_NODE_TAIL)==0xa0);
    assert(fc_get_u16(next+PC_NODE_Y)==2);
}

static void chunk(uint32_t block,uint32_t type,uint32_t length,uint32_t index) {
    fc_set_u32(block,type);
    fc_set_u32(block+4,length);
    fc_set_u32(block+8,index);
}

static void orders(void) {
    uint32_t table=TEST_RECORD(0x5000);
    fc_set_u32(PC_ORDER_TABLE,table);
    FcRandomState expected=*fc_random_state();
    for (int i=0;i<3;i++) {
        uint32_t item=descriptor(MS_CSAC,10+i,84),order=item+64,links=order+48,actor=links+20;
        chunk(order,0x74534143,48,10+i);
        chunk(links,0x6152534c,20,10+i);
        chunk(actor,0x74414354,16,10+i);
        fc_set_u32(links+12,MS_CNET);
        fc_set_u32(links+16,45);
        fc_set_u8(actor+12,FC_CLASS_PLAYER);
        fc_set_u32(item+48,4);
        fc_set_u16(order+PC_ORDER_PERIOD,i-1);
        uint16_t delay=5;
        if (i>0) {
            uint32_t draw=fc_draw(&expected.stream[0]).value;
            delay=i==1 ? 0 : draw%5;
        }
        assert(fc_load_actor_template(item));
        assert(fc_get_u32(table)==(unsigned)i+1 && fc_get_u32(table+4+4*i)==item);
        assert(fc_get_u32(item+PC_ORDER_DESCRIPTOR)==order);
        assert(fc_get_u16(order+PC_ORDER_PERIOD)==(i==1?0:5));
        assert(fc_get_u16(order+PC_ORDER_TIME)==delay);
        assert(fc_get_u32(order+PC_ORDER_CONDITION)==item+56 && fc_get_u32(order+PC_ORDER_ACTION)==item+60);
        assert(fc_get_u32(order+PC_ORDER_REQUEST)==FC_ACTOR_PLAYER);
        assert(fc_get_u32(order+PC_ORDER_REQUEST+4)==links+8 && fc_get_u32(links+8)==1);
        assert(fc_get_u32(links+16)==fc_find_descriptor(MS_CNET,45));
        assert(fc_get_u32(order+PC_ORDER_TEMPLATE)==actor+8);
        assert(fc_get_u32(order+PC_ORDER_REQUEST+12)==item);
        assert(!memcmp(&expected,fc_random_state(),sizeof expected));
    }
}

static uint32_t model(unsigned id) {
    uint32_t item=descriptor(MS_COBJ,id,320),data=item+64;
    chunk(data,0x34444749,60,1);
    fc_set_u32(data+PC_MODEL_FEATURES,3);
    chunk(data+60,0x33444242,32,1);
    chunk(data+92,0x3344544c,32,1);
    fc_set_u8(data+104,1);
    fc_set_u8(data+108,3);
    fc_set_u32(data+120,2);
    chunk(data+124,0x3344514c,20,1);
    chunk(data+144,0x3344414c,20,1);
    chunk(data+164,0x33445441,36,1);
    fc_set_u8(data+176,2);
    fc_set_u8(data+178,16);
    fc_set_u16(data+180,4);
    fc_set_u32(data+188,4);
    static const uint32_t types[]={0x34444e4c,0x3444564c,0x3344524c};
    static const unsigned offsets[]={PC_MODEL_NORMALS,PC_MODEL_VERTICES,PC_MODEL_RADII};
    for (unsigned i=0;i<3;i++) {
        uint32_t block=data+200+40*i;
        fc_set_u32(data+offsets[i],i+1);
        chunk(block,0x33445246,24,i+1);
        fc_set_u32(block+12,types[i]);
        fc_set_u32(block+16,1);
        fc_set_u32(block+20,7);
        chunk(block+24,types[i],16,7);
    }
    return item;
}

static void models(void) {
    fc_set_u32(0x4a0574,TEST_RECORD(0x10000));
    fc_set_u32(0x4a059c,TEST_RECORD(0x10400));
    fc_set_u32(0x4a0594,TEST_RECORD(0x10800));
    fc_set_u32(0x4a058c,TEST_RECORD(0x10c00));
    fc_set_u32(fc_draw_sheet_slot(2),TEST_RECORD(0x6000));
    uint32_t item=model(20),data=item+64;
    assert(fc_load_model(item) && fc_find_descriptor(MS_COBJ,20)==item);
    assert(fc_get_u32(data+PC_MODEL_BOXES)==data+68 && fc_get_u32(data+72)==48);
    assert(fc_get_u32(data+PC_MODEL_FEATURES)==(3|PC_MODEL_HAS_CHANNELS));
    assert(!fc_get_u8(data+108) && fc_get_u32(data+120)==TEST_RECORD(0x6000));
    assert(fc_get_u32(data+PC_MODEL_LINKS)==data+136 && fc_get_u32(data+148)==data+140);
    assert(fc_get_u32(0x4a057c)==data+144 && fc_get_u32(0x4a0580)==data+164);
    assert(fc_get_u16(data+180)==16384 && fc_get_u32(data+184)==data+192);
    assert(fc_get_u32(data+188)==data+108);
    assert(fc_get_u32(data+PC_MODEL_NORMALS)==data+216);
    assert(fc_get_u32(data+PC_MODEL_VERTICES)==data+256);
    assert(fc_get_u32(data+PC_MODEL_RADII)==data+296);
    for (unsigned i=0;i<3;i++) assert(fc_get_u32(data+220+40*i)==data+236+40*i);
    assert(fc_load_model(model(20)) && fc_find_descriptor(MS_COBJ,20)==item);

    /* A bad span or material tag used to leave the cursor in place.
       The previous model also left a valid reference in bank slot 7. */
    for (unsigned bad=0;bad<3;bad++) {
        uint32_t invalid=model(30+bad);
        if (!bad) fc_set_u32(invalid+68,0);
        if (bad==1) fc_set_u8(invalid+64+108,4);
        if (bad==2) fc_set_u32(invalid+64+224,0xdeadbeef);
        assert(!fc_load_model(invalid));
        assert(!fc_find_descriptor(MS_COBJ,30+bad));
        assert(fc_get_u32(0x4a057c)==data+144 && fc_get_u32(0x4a0580)==data+164);
    }
    incoming[0]=descriptor(MS_CACT,5,12);
    fc_poll_resource_queue();
    fc_reject_resource_queue();
    assert(!fc_take_resource() && fc_get_u32(PC_PHASE)==FC_PHASE_LEAVE);
}

int main(void) {
    assert(fc_test_world_begin());
    assert(fc_arena_begin());
    fc_arena_reset();
    fc_random_seed(1234);
    queue();
    graph();
    orders();
    models();
    fc_clear_descriptors();
    assert(!fc_get_u32(PC_DESCRIPTOR_TAIL));
    fc_arena_release_pools();
    fc_arena_end();
    fc_game_storage_end();
    return 0;
}
