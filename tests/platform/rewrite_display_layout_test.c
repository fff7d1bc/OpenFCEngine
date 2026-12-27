/* Check the remaining logical mode and window records. */
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include "platform/rewrite_display_layout.h"

#define FIELD(type,member,value) \
    _Static_assert(offsetof(type,member)==(value),#type "." #member)
#define SIZE(type,value) _Static_assert(sizeof(type)==(value),#type " bytes")

typedef struct {
    uint32_t width,height,bits;
    uint32_t reserved[2];
} Mode;
FIELD(Mode,width,PC_MODE_WIDTH);
FIELD(Mode,height,PC_MODE_HEIGHT);
FIELD(Mode,bits,PC_MODE_BITS);
SIZE(Mode,PC_MODE_BYTES);

typedef struct { int32_t left,top,right,bottom; } Rect;
FIELD(Rect,left,PC_RECT_LEFT);
FIELD(Rect,top,PC_RECT_TOP);
FIELD(Rect,right,PC_RECT_RIGHT);
FIELD(Rect,bottom,PC_RECT_BOTTOM);
SIZE(Rect,PC_RECT_BYTES);

/* These adjacent fields guard the record boundaries and used widths. */
_Static_assert(PC_DISPLAY_CLIENT+sizeof(Rect)==PC_DISPLAY_LEFT,"client");
_Static_assert(PC_DISPLAY_REGION+sizeof(Rect)+4==PC_DISPLAY_DEPTH,"presentation");
_Static_assert(PC_DISPLAY_SOURCE_X+4==PC_DISPLAY_SOURCE_Y,"paired offsets");
_Static_assert(PC_DISPLAY_RENDERER==0x511f90 && PC_DISPLAY_GLIDE==0x511fa4 &&
               PC_DISPLAY_THRASH==0x511fe4,"software selector");

int main(void) {
    for (uint32_t i=0;i<=PC_MODE_COUNT;i++) {
        assert(pc_display_mode(i)==0x487080+i*sizeof(Mode));
    }
    assert(pc_display_mode(UINT32_MAX)==0x487080-sizeof(Mode));
    assert(pc_display_mode(0x40000000u)==pc_display_mode(0));
    assert(PC_DISPLAY_FRONT_PITCH==0x511f7c && PC_DISPLAY_FRONT_BITS==0x511f4c);
    assert(PC_DISPLAY_BACK_PITCH==0x511f98 && PC_DISPLAY_BACK_BITS==0x511f64);
    return 0;
}
