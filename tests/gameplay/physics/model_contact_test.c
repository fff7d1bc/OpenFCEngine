/* A multi-part model has a broad envelope and two disjoint boxes.
   Test the returned part masks as seen from both actor orders. */
#include "record_setup.h"
#include "gameplay/physics/model_contact.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "platform/records.h"
#include <assert.h>
#include "contact_boxes.h"

enum { FIRST=TEST_RECORD(0x5000),SECOND=TEST_RECORD(0x6000) };
static void check_multiple_hits(void) {
    fc_test_world_clear();
    contact_three_parts(FIRST,SECOND);
    assert(fc_model_overlap(FIRST,SECOND)==0x60001000);
    assert(fc_model_overlap(SECOND,FIRST)==0x10006000);
}

static void check_relative_pose(void) {
    /* Two cubes at a grazing angle. The return projection inverts the
       already rounded relative pose, so actor order changes the answer. */
    fc_test_world_clear();
    contact_shape(FIRST,1);
    contact_shape(SECOND,1);
    const int32_t origin[2][3]={{73,261,-94},{-110,158,200}};
    const int32_t basis[9]={65536,0,0,0,60547,-25080,0,25080,60547};
    for (unsigned i=0;i<3;i++) {
        fc_set_u32(FIRST+PC_SHAPE_ORIGIN+4*i,origin[0][i]);
        fc_set_u32(SECOND+PC_SHAPE_ORIGIN+4*i,origin[1][i]);
    }
    for (unsigned i=0;i<9;i++) fc_set_u32(SECOND+PC_SHAPE_BASIS+4*i,basis[i]);
    assert(!fc_model_overlap(FIRST,SECOND));
    assert(fc_model_overlap(SECOND,FIRST)==0x80008000);

    /* The selected pose can precede the box table. Change frame zero
       to make accidentally reusing it observable. */
    uint32_t table=SECOND+256;
    fc_set_u16(SECOND+PC_SHAPE_FRAME,(uint16_t)-2);
    for (unsigned i=0;i<3;i++)
        fc_set_u16(pc_contact_boxes(table,-2)+PC_BOX_EXTENT+2*i,8);
    fc_set_u16(table+PC_BOX_FIRST+PC_BOX_CENTER,1024);
    assert(fc_model_overlap(SECOND,FIRST)==0x80008000);
    fc_set_u16(SECOND+PC_SHAPE_FRAME,0);
    assert(!fc_model_overlap(SECOND,FIRST));
}

int main(void) {
    unsigned char *world=fc_test_world_begin();
    assert(world);
    assert(fc_model_overlap(FIRST,SECOND)==0x00010001);
    contact_shape(FIRST,3);
    assert(!fc_model_overlap(FIRST,SECOND));
    fc_set_u32(SECOND+PC_SHAPE_X,512);
    assert(fc_model_overlap(FIRST,SECOND)==0x20000001);
    assert(fc_model_overlap(SECOND,FIRST)==0x00012000);
    contact_shape(SECOND,1);
    assert(!fc_model_overlap(FIRST,SECOND));
    fc_set_u32(SECOND+PC_SHAPE_ORIGIN,512);
    assert(fc_model_overlap(FIRST,SECOND)==0x20008000);
    assert(fc_model_overlap(SECOND,FIRST)==0x80002000);
    /* Bounding faces touch without penetrating. */
    fc_set_u32(SECOND+PC_SHAPE_ORIGIN,768);
    assert(!fc_model_overlap(FIRST,SECOND));
    fc_set_u32(SECOND+PC_SHAPE_ORIGIN,752);
    assert(fc_model_overlap(FIRST,SECOND)==0x20008000);
    assert(fc_get_u32(SECOND+PC_SHAPE_ORIGIN)==752);
    check_multiple_hits();
    check_relative_pose();

    enum { ORIGIN=0x4a3ad8,STRIDE=0x4a3adc,LAST_ROW=0x4a3ae0,DATA=0x4a3ae4 };
    fc_set_u32(ORIGIN,10);
    fc_set_u32(STRIDE,2);
    fc_set_u32(LAST_ROW,0);
    fc_set_u32(DATA,SECOND);
    fc_set_u8(SECOND,(uint8_t)-1); fc_set_u8(SECOND+1,3);
    fc_set_u8(SECOND+2,1); fc_set_u8(SECOND+3,5);
    fc_set_u32(FIRST,10+8192); fc_set_u32(FIRST+8,10+8192);
    assert(fc_flight_height(FIRST)==512);
    fc_set_u32(FIRST,10); fc_set_u32(FIRST+8,10);
    assert((int32_t)fc_flight_height(FIRST)==-256);
    fc_set_u32(FIRST,10+16383); fc_set_u32(FIRST+8,10+16383);
    assert(fc_flight_height(FIRST)==1278);
    fc_set_u32(FIRST,10+16384);
    assert(fc_flight_height(FIRST)==0x8000);
    fc_game_storage_end();
    return 0;
}
