#include <assert.h>
#include "gameplay/physics/rewrite_contact_layout.h"

static void check_ring(void) {
    uint8_t count=0;
    unsigned slots[8]={0};
    for (unsigned i=0;i<256;i++) {
        FcContactInsert entry=fc_contact_insert(count);
        assert(entry.slot==i%8);
        slots[entry.slot]=i;
        count=entry.next;
        assert(count==(i+1)%256);
        if (count==10) {
            const unsigned order[]={8,9,2,3,4,5,6,7};
            for (unsigned j=0;j<8;j++) assert(slots[j]==order[j]);
        }
    }
    assert(pc_contact_ring(0)==0x50e2e0 && pc_contact_ring(1)==0x50e324);
    assert(pc_contact_entry(pc_contact_ring(1),7)+8==PC_CONTACT_RING_END);
    assert(PC_CONTACT_RING_END==0x50e368);
}

static void check_frames(void) {
    assert(pc_contact_boxes(0x200,0)==0x208);
    assert(pc_contact_boxes(0x200,3)==0x238);
    assert(pc_contact_boxes(0x200,-1)==0x1f8);
}

int main(void) {
    check_ring();
    check_frames();
}
