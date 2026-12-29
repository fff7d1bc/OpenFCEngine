#ifndef FC_TEST_CONTACT_BOXES_H
#define FC_TEST_CONTACT_BOXES_H
#include "gameplay/physics/rewrite_contact_layout.h"
#include "platform/records.h"

static inline void contact_shape(uint32_t key,unsigned count) {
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

/* Parts one and two of the left model touch part three of the right.
   Other parts overlap the envelope and miss the individual cubes. */
static inline void contact_three_parts(uint32_t left,uint32_t right) {
    contact_shape(left,3);
    contact_shape(right,4);
    uint32_t first=right+256+PC_BOX_FIRST;
    fc_set_u16(first+16+PC_BOX_CENTER,(uint16_t)-56);
    fc_set_u16(first+32+PC_BOX_CENTER,56);
    fc_set_u16(first+48+PC_BOX_CENTER,0);
    fc_set_u16(first+48+PC_BOX_EXTENT,40);
}
#endif
