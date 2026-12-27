/* Class 95 record geometry, selection, timing and contact decisions. */
#include <assert.h>
#include <stddef.h>
#include "resources/native_lifetime.h"
#include "gameplay/missions/native_region.h"
#include "rendering/view/native_view.h"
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
    assert(fc_region_layer(0)==UINT32_MAX && fc_region_layer(1)==UINT32_MAX-1);
    assert(fc_region_layer(2)==0 && fc_region_layer(-1)==UINT32_MAX-2);
    for (int32_t n=INT16_MIN;n<=INT16_MAX;++n) {
        int32_t half=n<0?-((-n)>>1):n>>1;
        assert(fc_region_half_extent(n)==half);
        assert(fc_region_center(n)==(uint32_t)(n*256));
        assert(fc_region_extent(n)==(uint32_t)(n*16));
    }
}

static void check_axes(void) {
    /* A radius of five expands a half-width of 32 to 37 in either direction. */
    for (int side=-1;side<=1;side+=2)
        for (int d=36;d<=38;++d) {
            uint32_t point=768+side*d;
            FcRegionAxis contact=fc_region_contact_axis(point,3,2,5);
            FcRegionAxis camera=fc_region_camera_axis(fc_view_gap(point,3,5),2);
            assert(contact.extent==32 && (int32_t)contact.gap==d-37);
            assert(camera.extent==32 && (int32_t)camera.gap==d-5);
            assert(contact.inside==(d==36) && camera.inside==(d!=38));
        }
    /* Signed comparison and checking the sign of a wrapping subtraction
       disagree at these two limits, even away from the boundary. */
    assert(!fc_region_contact_axis(0x80000000u,0,1,0).inside);
    assert(fc_region_camera_axis(fc_view_gap(0x80000000u,0,0),1).inside);
    assert(fc_region_contact_axis(INT32_MAX,0,-1,0).inside);
    assert(!fc_region_camera_axis(fc_view_gap(INT32_MAX,0,0),-1).inside);
}

static void check_selection(void) {
    assert(FC_REGION_PLAYER_FILTER==0xffff && FC_REGION_SCRIPT_MASK==0x7fff);
    assert(fc_region_matches(0x4123,0x4123));
    assert(!fc_region_matches(0x4123,0x123) && !fc_region_matches(0xc123,0x4123));
    assert(!fc_region_matches(0x8000,INT16_MIN) && !fc_region_matches(0xfffe,-2));
    for (unsigned kind=0;kind<256;++kind)
        assert(fc_region_candidate(kind)==(kind!=18 && kind!=21));
    FcRegionDistance a=fc_region_distance(-7,3),b=fc_region_distance(3,-7);
    assert(a.distance==9 && b.distance==9 && !a.sign && !b.sign);
    assert(!fc_region_nearer(a,b.distance) && fc_region_nearer(a,10));
    a=fc_region_distance(INT32_MIN,0);
    assert(a.distance==0xc0000000u && a.sign==UINT32_MAX && fc_region_nearer(a,0));
    b=fc_region_distance(0,INT32_MIN);
    assert(b.distance==a.distance && b.sign==a.sign);
}

static void check_timing(void) {
    assert(!fc_region_scan_due(600,599) && !fc_region_scan_due(600,600));
    assert(fc_region_scan_due(600,601) && fc_region_scan_due(0xffff,0x10000));
    assert(!fc_region_scan_due(0,UINT32_MAX) && !fc_region_scan_due(0,0x80000000u));
    assert(fc_region_countdown(600,600)==0 && fc_region_countdown(1,2)==65535);
    assert(fc_region_countdown(601,0x10001)==600);
    assert(fc_region_scan_interval(0)==600 && fc_region_scan_interval(63)==663);
    assert(fc_region_scan_interval(64)==600 && fc_region_scan_interval(UINT32_MAX)==663);
}

static void check_flags(void) {
    assert(FC_REGION_COMMAND==124 && FC_REGION_DISABLED==16 && FC_REGION_CAMERA==64);
    assert(FC_REGION_RETIRE_ACTOR==1 && FC_REGION_CHECK_PLAYER==4);
    assert(fc_region_command(0)==FC_REGION_DISABLE && fc_region_command(1)==FC_REGION_ENABLE);
    assert(fc_region_command(2)==FC_REGION_REMOVE && fc_region_command(0x10001)==FC_REGION_REMOVE);
    for (unsigned flags=0;flags<256;++flags) {
        FcRegionContact result=fc_region_after_contact(flags);
        assert(result.remove==!(flags&2) && result.test==(255-flags)/2);
    }
}

int main(void) {
    check_record();
    check_axes();
    check_selection();
    check_timing();
    check_flags();
    return 0;
}
