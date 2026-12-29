/* Compare the C layout with the published offsets. Encounter behavior
   and signed coordinate boundaries are checked in regions/tests.rs. */
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include "gameplay/missions/rewrite_region_layout.h"

/* Check the stored record layout independently of the field constants. */
typedef struct {
    int16_t x,y,z;
    uint16_t untouched;
    uint32_t id;
    int16_t half_x,half_y,half_z,filter;
    uint8_t flags,pending;
    uint16_t delay;
    uint32_t script,actor,actor_id,next;
} RegionRecord;

static void check_record(void) {
    assert(PC_REGION_HEAD==0x4a05ac && PC_REGION_BYTES==sizeof(RegionRecord));
#define FIELD(slot,member) assert(PC_REGION_##slot==offsetof(RegionRecord,member))
    FIELD(X,x); FIELD(Y,y); FIELD(Z,z); FIELD(ID,id);
    FIELD(HALF_X,half_x); FIELD(HALF_Y,half_y); FIELD(HALF_Z,half_z);
    FIELD(FILTER,filter); FIELD(FLAGS,flags); FIELD(PENDING,pending); FIELD(DELAY,delay);
    FIELD(SCRIPT,script); FIELD(ACTOR,actor); FIELD(ACTOR_ID,actor_id); FIELD(NEXT,next);
#undef FIELD
    assert(PC_REGION_LENGTH_Z==20 && PC_REGION_LENGTH_X==22 && PC_REGION_LENGTH_Y==24);
}

int main(void) {
    check_record();
    return 0;
}
