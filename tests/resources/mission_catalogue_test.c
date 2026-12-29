/* Exercise the mission queue and in-place bindings with synthetic records. */
#include "record_setup.h"
#include "resources/mission_catalogue.h"
#include "mission_pool.h"
#include "resources/descriptor_list.h"
#include "platform/records.h"
#include "gameplay/physics/floor.h"
#include "terrain_queries.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_actor_order.h"
#include "gameplay/ai/rewrite_route_layout.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/missions/native_missionlife.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "random_check.h"
#include <assert.h>

/* Test the catalogue in isolation from archive parsing and script execution. */
void fc_test_enqueue_resource(uint32_t item);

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
    uint32_t first=descriptor(MS_CCTR,1,0),later=descriptor(MS_CDCS,2,12+5*8);
    fc_set_u32(later+72,5);
    fc_set_u32(PC_PHASE,FC_PHASE_LOADING);
    fc_set_u32(PC_RPNS_BASE,80);
    fc_test_enqueue_resource(first);
    fc_test_enqueue_resource(later);
    assert(fc_get_u32(first+PC_RESOURCE_NEXT)==later);
    assert(fc_get_u32(later+PC_RESOURCE_PREVIOUS)==first);
    assert(fc_take_resource()==first);
    assert(fc_get_u32(first+PC_RESOURCE_OFFSETS)==80);
    fc_pool_free(first);
    fc_set_u32(PC_PHASE,FC_PHASE_PLAY);
    assert(!fc_take_resource() && !fc_get_u32(later+PC_RESOURCE_OFFSETS));
    uint32_t duplicate=descriptor(MS_CDCS,2,12);
    fc_test_enqueue_resource(duplicate);
    assert(fc_get_u32(later+PC_RESOURCE_NEXT)==duplicate);
    fc_set_u32(PC_PHASE,FC_PHASE_OUTRO);
    fc_set_u32(PC_RPNS_BASE,320);
    assert(fc_take_resource()==later);
    for (unsigned i=0;i<3;i++) assert(fc_get_u32(pc_resource_offset_slot(later,i))==320);
    assert(fc_load_sprite_sequence(later));
    assert(fc_take_resource()==duplicate);
    assert(fc_load_sprite_sequence(duplicate));
    assert(!fc_load_sprite_sequence(descriptor(MS_CDCS,3,11)));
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
    assert(fc_load_route_graph(item));
    assert(fc_get_u32(PC_GRAPH_COUNT)==1 && fc_get_u32(PC_GRAPH_TABLE)==graph);
    assert((int16_t)fc_get_u16(node+PC_NODE_X)==-1 && fc_get_u16(node+PC_NODE_Z)==3);
    assert((int16_t)fc_get_u16(node+PC_NODE_Y)==-3 && fc_get_u8(node+PC_NODE_TAIL)==0xa0);
    assert(fc_get_u16(next+PC_NODE_Y)==2);

    /* A duplicate keeps its owner. Reject a truncated new graph or an
       entry that would overwrite the count at the end of the directory. */
    assert(fc_load_route_graph(descriptor(MS_CNET,45,0)));
    uint32_t bad=descriptor(MS_CNET,46,27);
    fc_set_u16(bad+76+PC_ROUTE_COUNT,1);
    assert(!fc_load_route_graph(bad));
    assert(!fc_find_descriptor(MS_CNET,46) && fc_get_u32(PC_GRAPH_COUNT)==1);
    fc_set_u32(PC_GRAPH_COUNT,(PC_GRAPH_COUNT-PC_GRAPH_TABLE)/4);
    assert(!fc_load_route_graph(descriptor(MS_CNET,47,16)));
    assert(fc_get_u32(PC_GRAPH_COUNT)==32 && !fc_find_descriptor(MS_CNET,47));
    fc_set_u32(PC_GRAPH_COUNT,1);
}

static void chunk(uint32_t block,uint32_t type,uint32_t length,uint32_t index) {
    fc_set_u32(block,type);
    fc_set_u32(block+4,length);
    fc_set_u32(block+8,index);
}

static void orders(void) {
    uint32_t table=TEST_RECORD(0x5000);
    fc_set_u32(PC_ORDER_TABLE,table);
    FcRandomState expected=fc_random_snapshot();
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
        assert(random_matches(&expected));
    }
}

static void order_limits(void) {
    uint32_t table=fc_get_u32(PC_ORDER_TABLE);
    fc_set_u32(table,127);
    fc_set_u32(table+0x204,0x76543210);
    FcRandomState expected=fc_random_snapshot();
    for (unsigned i=0;i<3;i++) {
        uint32_t item=descriptor(MS_CSAC,60+i,76),order=item+64;
        chunk(order,0x74534143,48,60+i);
        chunk(order+48,0x6152534c,12,60+i);
        chunk(order+60,0x74414354,16,60+i);
        fc_set_u8(order+72,254); /* an unknown class keeps handler zero */
        fc_set_u32(item+48,i==0?9:4);
        fc_set_u32(item+52,4);
        if (i==1) {
            assert(fc_load_actor_template(item));
            fc_draw(&expected.stream[0]);
            assert(fc_get_u32(table)==128 && fc_get_u32(table+0x200)==item);
            assert(!fc_get_u32(order+PC_ORDER_REQUEST));
        } else {
            assert(!fc_load_actor_template(item));
            assert(!fc_find_descriptor(MS_CSAC,60+i));
        }
        assert(fc_get_u32(table+0x204)==0x76543210 && random_matches(&expected));
    }
}

/* One box with three poses, one face, one animated material and one
   geometry block shared by all three frames of each reference table. */
enum {
    BOUNDS=60, MATERIAL=BOUNDS+64, DRAW=MATERIAL+32, PALETTE=DRAW+28,
    CHANNEL=PALETTE+20, TABLES=CHANNEL+40, TABLE_SIZE=48,
    MODEL_BYTES=TABLES+3*TABLE_SIZE
};

static uint32_t model_with_block(unsigned id,uint32_t type,unsigned count) {
    unsigned extra=count?16+8*count:0;
    uint32_t item=descriptor(MS_COBJ,id,MODEL_BYTES+extra),data=item+64;
    chunk(data,0x34444749,BOUNDS,1);
    fc_set_u32(data+PC_MODEL_FEATURES,3);
    chunk(data+BOUNDS,0x33444242,64,1);
    chunk(data+MATERIAL,0x3344544c,32,1);
    fc_set_u8(data+MATERIAL+12,1);
    fc_set_u8(data+MATERIAL+16,3);
    fc_set_u32(data+MATERIAL+28,2);
    chunk(data+DRAW,0x3344514c,28,1);
    fc_set_u32(data+DRAW+12,1);
    chunk(data+PALETTE,0x3344414c,20,1);
    chunk(data+CHANNEL,0x33445441,40,1);
    fc_set_u8(data+CHANNEL+12,2);
    fc_set_u8(data+CHANNEL+14,16);
    fc_set_u16(data+CHANNEL+16,4);
    fc_set_u32(data+CHANNEL+24,4);
    static const uint32_t types[]={0x34444e4c,0x3444564c,0x3344524c};
    static const unsigned offsets[]={PC_MODEL_NORMALS,PC_MODEL_VERTICES,PC_MODEL_RADII};
    for (unsigned i=0;i<3;i++) {
        uint32_t block=data+TABLES+TABLE_SIZE*i;
        fc_set_u32(data+offsets[i],i+1);
        chunk(block,0x33445246,32,i+1);
        fc_set_u32(block+12,types[i]);
        fc_set_u32(block+16,3);
        for (unsigned f=0;f<3;f++) fc_set_u32(block+20+4*f,7);
        chunk(block+32,types[i],16,7);
    }
    if (extra) {
        chunk(data+MODEL_BYTES,type,extra,7);
        fc_set_u32(data+MODEL_BYTES+12,count);
    }
    return item;
}

static uint32_t model(unsigned id) { return model_with_block(id,0,0); }

static void models(void) {
    fc_set_u32(0x4a0574,TEST_RECORD(0x10000));
    fc_set_u32(0x4a059c,TEST_RECORD(0x10400));
    fc_set_u32(0x4a0594,TEST_RECORD(0x10800));
    fc_set_u32(0x4a058c,TEST_RECORD(0x10c00));
    fc_set_u32(fc_draw_sheet_slot(2),TEST_RECORD(0x6000));
    uint32_t item=model(20),data=item+64;
    assert(fc_load_model(item) && fc_find_descriptor(MS_COBJ,20)==item);
    assert(fc_get_u32(data+PC_MODEL_BOXES)==data+BOUNDS+8 && fc_get_u32(data+BOUNDS+12)==48);
    assert(fc_get_u32(data+PC_MODEL_FEATURES)==(3|PC_MODEL_HAS_CHANNELS));
    assert(!fc_get_u8(data+MATERIAL+16) && fc_get_u32(data+MATERIAL+28)==TEST_RECORD(0x6000));
    assert(fc_get_u32(data+PC_MODEL_LINKS)==data+DRAW+12);
    assert(fc_get_u32(data+PALETTE+4)==data+DRAW+16);
    assert(fc_get_u32(0x4a057c)==data+PALETTE && fc_get_u32(0x4a0580)==data+CHANNEL);
    assert(fc_get_u16(data+CHANNEL+16)==16384);
    assert(fc_get_u32(data+CHANNEL+20)==data+CHANNEL+28);
    assert(fc_get_u32(data+CHANNEL+24)==data+MATERIAL+16);
    assert(fc_get_u32(data+PC_MODEL_NORMALS)==data+TABLES+16);
    assert(fc_get_u32(data+PC_MODEL_VERTICES)==data+TABLES+TABLE_SIZE+16);
    assert(fc_get_u32(data+PC_MODEL_RADII)==data+TABLES+2*TABLE_SIZE+16);
    for (unsigned i=0;i<3;i++) {
        uint32_t table=data+TABLES+TABLE_SIZE*i;
        for (unsigned f=0;f<3;f++) assert(fc_get_u32(table+20+4*f)==table+44);
    }
    assert(fc_load_model(model(20)) && fc_find_descriptor(MS_COBJ,20)==item);

    /* Each failure must leave the published model and both lists intact.
       The first model left a valid pointer in bank slot 7. A missing
       block in the new model must never reuse that stale entry. */
    for (unsigned bad=0;bad<12;bad++) {
        uint32_t invalid=bad==11?model_with_block(30+bad,0x3444564c,3):model(30+bad),body=invalid+64;
        switch (bad) {
        case 0: fc_set_u32(body+4,0); break;
        case 1: fc_set_u8(body+MATERIAL+16,4); break;
        case 2: fc_set_u32(body+TABLES+40,8); break;
        case 3: fc_set_u32(body+TABLES+16,2); break;
        case 4: fc_set_u32(body+BOUNDS+8,2); break;
        case 5: fc_set_u32(body+MATERIAL+28,11); break;
        case 6: fc_set_u32(body+CHANNEL+20,1); break;
        case 7: fc_set_u8(body+PALETTE+12,1); break;
        case 8: fc_set_u32(body+DRAW+12,2); break;
        case 9: fc_set_u32(body+TABLES+44,1); break;
        case 10: fc_set_u32(body+DRAW+16,0x0303); break; /* empty point list */
        case 11: /* A texture cannot start at the single-colour record. */
            fc_set_u32(body+DRAW+16,0x0383);
            break;
        }
        assert(!fc_load_model(invalid));
        assert(!fc_find_descriptor(MS_COBJ,30+bad));
        assert(fc_get_u32(0x4a057c)==data+PALETTE && fc_get_u32(0x4a0580)==data+CHANNEL);
    }
    /* Rigid models read normals in place. Only projected points must
       fit the 256-element output allocation. */
    assert(fc_load_model(model_with_block(21,0x34444e4c,400)));
    assert(fc_load_model(model_with_block(22,0x3444564c,256)));
    uint32_t surfaces=fc_get_u32(0x4a0580),palettes=fc_get_u32(0x4a057c);
    assert(!fc_load_model(model_with_block(23,0x3444564c,257)));
    assert(!fc_find_descriptor(MS_COBJ,23));
    assert(fc_get_u32(0x4a057c)==palettes && fc_get_u32(0x4a0580)==surfaces);

    fc_test_enqueue_resource(descriptor(MS_CACT,5,12));
    fc_reject_resource_queue();
    assert(!fc_take_resource() && fc_get_u32(PC_PHASE)==FC_PHASE_LEAVE);
}

int main(void) {
    assert(fc_test_world_begin());
    fc_test_terrain(NULL,fc_ranked_floor,NULL,NULL);
    assert(fc_arena_begin());
    fc_arena_reset();
    fc_random_seed(1234);
    queue();
    graph();
    orders();
    order_limits();
    models();
    fc_clear_descriptors();
    assert(!fc_get_u32(PC_DESCRIPTOR_TAIL));
    fc_arena_release_pools();
    fc_arena_end();
    fc_game_storage_end();
    return 0;
}
