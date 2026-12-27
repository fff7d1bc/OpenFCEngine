/* Floor selection with a synthetic three-layer section and two moving
   platforms. Use the same triangle orientation and root tables as play. */
#include "record_setup.h"
#include "gameplay/physics/floor.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "gameplay/actors/rewrite_moving_platform_layout.h"
#include "core/startup/native_initial_geometry.h"
#include "math/native_math.h"
#include "math/native_vector.h"
#include "resources/native_lifetime.h"
#include "platform/records.h"
#include <assert.h>

enum {
    GRID=TEST_RECORD(0x5000), DIRECTORY=TEST_RECORD(0x6000), SECTION=TEST_RECORD(0x7000),
    ROOTS=TEST_RECORD(0x9000), FIRST=TEST_RECORD(0xa000), SECOND=TEST_RECORD(0xb000)
};
static void setup(void) {
    unsigned char *world=fc_test_world_begin();
    assert(world);
    fc_geo_terrain(world);
    fc_set_u32(0x4a2b58,ROOTS);
    for (unsigned i=0;i<FC_ROOT_COUNT;i++) {
        uint32_t root=fc_root_q16(fc_reciprocal(i));
        fc_set_u16(ROOTS+2*i,fc_norm_table_entry(root,(int)fc_bit_index(root)-10));
    }
    fc_set_u32(PC_TERRAIN_GRID,GRID);
    fc_set_u32(PC_TERRAIN_SECTIONS,DIRECTORY);
    fc_set_u32(GRID+4,2);
    fc_set_u32(GRID+8,2);
    fc_set_u32(GRID+36,0x10007);
    fc_set_u32(DIRECTORY+4,SECTION);
    fc_set_u8(SECTION+0x370,7);
    fc_set_u8(SECTION+0x371,0x42);
    fc_set_u8(SECTION+0x372,9);
    for (unsigned i=0;i<17*17;i++) {
        fc_set_u8(SECTION+12+3*i,(uint8_t)-4);
        fc_set_u8(SECTION+13+3*i,2);
        fc_set_u8(SECTION+14+3*i,9);
    }
}

static void face(unsigned index,unsigned shape,unsigned channel) {
    fc_set_u32(SECTION+0x5d0+4*index,(shape<<15)|(channel<<13));
}

static void layers(void) {
    uint32_t point[3]={0,0,0},normal[3]={1,2,3},support=5,material=11;
    assert(!fc_floor_height(point,normal,&material,&support));
    assert(support==5 && !material && normal[0]==1 && normal[1]==2 && normal[2]==3);
    /* File order is high, low, middle. Ranked queries include the
       masked middle surface. A regular query skips it. */
    fc_set_u16(SECTION+0x3cc,3);
    face(0,70,2);
    face(1,68,0);
    face(2,69,1);
    assert(fc_ranked_floor(point,-3)==0 && fc_ranked_floor(point,3)==0);
    assert((int32_t)fc_ranked_floor(point,-2)==-1024);
    assert(fc_ranked_floor(point,-1)==2304);
    assert((int32_t)fc_ranked_floor(point,0)==-1024);
    assert(fc_ranked_floor(point,1)==512 && fc_ranked_floor(point,2)==2304);
    point[1]=1000;
    assert((int32_t)fc_floor_height(point,normal,&material,&support)==-1024);
    assert(support==0 && material==7 && !normal[0] && !normal[2] && normal[1]>0);
    point[1]=2304-512;
    assert((int32_t)fc_floor_height(point,NULL,&material,NULL)==-1024);
    point[1]++;
    assert(fc_floor_height(point,NULL,&material,NULL)==2304 && material==9);
    point[1]=2304-512+8192;
    assert(fc_floor_height(point,NULL,&material,NULL)==2304 && !material);
    point[1]=(uint32_t)-5000;
    assert((int32_t)fc_floor_height(point,NULL,&material,NULL)==-1024 && material==7);
    point[0]=1u<<17;
    assert(!fc_ranked_floor(point,0));
    point[0]=0;
    point[2]=UINT32_MAX;
    assert(!fc_floor_height(point,NULL,NULL,NULL));
    point[2]=0;
    /* A wall stops traversal. A missing rank has the empty-column result
       even after a previous query has populated that rank. */
    face(1,71,0);
    assert(fc_ranked_floor(point,0)==2304);
    assert(fc_ranked_floor(point,1)==0 && fc_ranked_floor(point,2)==0);
    fc_set_u16(SECTION+0x3cc,1);
    face(0,0,0);
    assert(!fc_ranked_floor(point,0));
    point[0]=point[2]=4096;
    assert((int32_t)fc_ranked_floor(point,0)==-1024);
}

static void platform(uint32_t actor,unsigned index,unsigned top) {
    uint32_t model=actor+256,bounds=model+128;
    uint32_t entry=PC_PLATFORM_SUPPORT_LIST+index*PC_PLATFORM_SUPPORT_BYTES;
    fc_set_u32(entry,actor);
    fc_set_u8(entry+4,31+index);
    fc_set_u32(actor+PC_ACTOR_FLAGS,0x20000000);
    fc_set_u16(actor+PC_PLATFORM_DISTANCE_LIMIT,512);
    fc_set_u32(actor+PC_ACTOR_MODEL,model);
    for (unsigned i=0;i<3;i++) fc_set_u32(actor+PC_ACTOR_BASIS+16*i,65536);
    fc_set_u32(model+PC_PLATFORM_MODEL_BOUNDS,bounds);
    fc_set_u32(bounds,2);
    fc_set_u32(bounds+4,16);
    /* Skip the outer envelope. The individual box starts at +24. */
    uint32_t box=bounds+24;
    fc_set_u16(box+2,top/32);
    fc_set_u16(box+6,64);
    fc_set_u16(box+8,top/32);
    fc_set_u16(box+10,64);
}

static void platforms(void) {
    uint32_t point[3]={1024,0,0},normal[3],support=1,material=2;
    face(0,68,0);
    fc_set_u32(PC_PLATFORM_SUPPORT_COUNT,2);
    platform(FIRST,0,768);
    platform(SECOND,1,1536);
    assert((int32_t)fc_floor_height(point,normal,&material,NULL)==-1024);
    assert(fc_floor_height(point,normal,&material,&support)==768);
    assert(support==FIRST && material==31 && normal[1]==65536);
    fc_set_u32(FIRST+PC_ACTOR_FLAGS,0);
    assert(fc_floor_height(point,NULL,&material,&support)==1536);
    assert(support==SECOND && material==32);
    point[0]++;
    assert((int32_t)fc_floor_height(point,NULL,NULL,&support)==-1024 && !support);
    point[0]=0;
    point[1]=3000;
    face(0,70,2);
    assert(fc_floor_height(point,NULL,&material,&support)==2304);
    assert(!support && material==9);

    uint32_t pose[12]={65536,0,0,0,65536,0,0,0,65536,10,20,30};
    fc_local_point(pose,point,point);
    assert(point[0]==10 && point[1]==3020 && point[2]==30);
}

int main(void) {
    setup();
    layers();
    platforms();
    fc_game_storage_end();
    return 0;
}
