/* A multi-part model has a broad envelope and two disjoint boxes.
   Test the returned part masks as seen from both actor orders. */
#include "record_setup.h"
#include "gameplay/physics/model_contact.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "platform/records.h"
#include <assert.h>

enum { FIRST=TEST_RECORD(0x5000),SECOND=TEST_RECORD(0x6000) };
static void shape(uint32_t key,unsigned count) {
    uint32_t model=key+128,table=key+256;
    fc_set_u32(key+PC_SHAPE_MODEL,model);
    fc_set_u32(model+PC_MODEL_CONTACT_FLAGS,PC_MODEL_HAS_BOXES);
    fc_set_u32(model+PC_MODEL_CONTACT_BOXES,table);
    fc_set_u32(table+PC_BOX_COUNT,count);
    fc_set_u32(table+PC_BOX_STRIDE,16);
    for (unsigned i=0;i<3;i++) fc_set_u32(key+PC_SHAPE_BASIS+i*16,65536);
    for (unsigned part=0;part<count;part++) {
        uint32_t box=table+PC_BOX_FIRST+16*part;
        for (unsigned i=0;i<3;i++) fc_set_u16(box+PC_BOX_EXTENT+i*2,8);
        if (count>1) {
            if (!part) fc_set_u16(box+PC_BOX_EXTENT,64);
            else fc_set_u16(box+PC_BOX_CENTER,part==1?(uint16_t)-32:32);
        }
    }
}

int main(void) {
    unsigned char *world=fc_test_world_begin();
    assert(world);
    assert(fc_model_overlap(FIRST,SECOND)==0x00010001);
    shape(FIRST,3);
    assert(!fc_model_overlap(FIRST,SECOND));
    fc_set_u32(SECOND+PC_SHAPE_X,512);
    assert(fc_model_overlap(FIRST,SECOND)==0x20000001);
    assert(fc_model_overlap(SECOND,FIRST)==0x00012000);
    shape(SECOND,1);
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

    enum { ORIGIN=0x4a3ad8,STRIDE=0x4a3adc,LAST_ROW=0x4a3ae0,DATA=0x4a3ae4 };
    fc_set_u32(ORIGIN,10);
    fc_set_u32(STRIDE,2);
    fc_set_u32(LAST_ROW,0);
    fc_set_u32(DATA,SECOND);
    fc_set_u8(SECOND,(uint8_t)-1); fc_set_u8(SECOND+1,3);
    fc_set_u8(SECOND+2,1); fc_set_u8(SECOND+3,5);
    fc_set_u32(FIRST,10+8192); fc_set_u32(FIRST+8,10+8192);
    assert(fc_flight_height(FIRST)==512);
    fc_set_u32(FIRST,10+16384);
    assert(fc_flight_height(FIRST)==0x8000);
    fc_game_storage_end();
    return 0;
}
