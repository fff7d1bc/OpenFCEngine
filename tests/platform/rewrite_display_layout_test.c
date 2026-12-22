/* Check the image layout using only the 32-bit wire shapes. These are
   test records, never casts into live memory or host DirectDraw objects. */
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include "platform/rewrite_display_layout.h"

#define FIELD(type,member,value) \
    _Static_assert(offsetof(type,member)==(value),#type "." #member)
#define SIZE(type,value) _Static_assert(sizeof(type)==(value),#type " bytes")

typedef struct {
    uint32_t width,height,bits;
    uint8_t available,reserved[3];
    uint32_t enumeration;
} Mode;
FIELD(Mode,width,PC_MODE_WIDTH);
FIELD(Mode,height,PC_MODE_HEIGHT);
FIELD(Mode,bits,PC_MODE_BITS);
FIELD(Mode,available,PC_MODE_AVAILABLE);
FIELD(Mode,enumeration,PC_MODE_ENUM_INDEX);
SIZE(Mode,PC_MODE_BYTES);

typedef struct { uint32_t width,height,bits; } Enumerated;
FIELD(Enumerated,width,PC_ENUM_WIDTH);
FIELD(Enumerated,height,PC_ENUM_HEIGHT);
FIELD(Enumerated,bits,PC_ENUM_BITS);
SIZE(Enumerated,PC_ENUM_BYTES);

typedef struct { int32_t left,top,right,bottom; } Rect;
FIELD(Rect,left,PC_RECT_LEFT);
FIELD(Rect,top,PC_RECT_TOP);
FIELD(Rect,right,PC_RECT_RIGHT);
FIELD(Rect,bottom,PC_RECT_BOTTOM);
SIZE(Rect,PC_RECT_BYTES);

typedef struct {
    uint32_t size,flags,fourcc,bits,red,green,blue,alpha;
} PixelFormat;
FIELD(PixelFormat,bits,PC_FORMAT_BITS);
FIELD(PixelFormat,red,PC_FORMAT_RED);
FIELD(PixelFormat,green,PC_FORMAT_GREEN);
FIELD(PixelFormat,blue,PC_FORMAT_BLUE);
SIZE(PixelFormat,PC_FORMAT_BYTES);

typedef struct {
    uint32_t size,flags,height,width;
    int32_t pitch;
    uint32_t count,unused[3],pixels,keys[4][2];
    PixelFormat format;
    uint32_t caps;
} Surface;
FIELD(Surface,flags,PC_DESC_FLAGS);
FIELD(Surface,height,PC_DESC_HEIGHT);
FIELD(Surface,width,PC_DESC_WIDTH);
FIELD(Surface,pitch,PC_DESC_PITCH);
FIELD(Surface,count,PC_DESC_BACK_COUNT);
FIELD(Surface,pixels,PC_DESC_PIXELS);
FIELD(Surface,format,PC_DESC_FORMAT);
FIELD(Surface,caps,PC_DESC_CAPS);
SIZE(Surface,DI_DESC_SIZE);
_Static_assert(PC_DESC_FORMAT+PC_FORMAT_BITS==84,"enumerated depth");
_Static_assert(PC_CAPS_FLAGS==4 && PC_CAPS_BYTES==380,"display capabilities");
_Static_assert(PC_BLT_COLOR==80 && PC_BLT_BYTES==100,"fill effects");

typedef struct {
    uint32_t style,proc,class_extra,window_extra,instance,icon,cursor,background,menu,name;
} WindowClass;
FIELD(WindowClass,style,PC_WND_STYLE);
FIELD(WindowClass,proc,PC_WND_PROC);
FIELD(WindowClass,class_extra,PC_WND_CLASS_EXTRA);
FIELD(WindowClass,window_extra,PC_WND_WINDOW_EXTRA);
FIELD(WindowClass,instance,PC_WND_INSTANCE);
FIELD(WindowClass,icon,PC_WND_ICON);
FIELD(WindowClass,cursor,PC_WND_CURSOR);
FIELD(WindowClass,background,PC_WND_BACKGROUND);
FIELD(WindowClass,menu,PC_WND_MENU);
FIELD(WindowClass,name,PC_WND_CLASS);
SIZE(WindowClass,PC_WND_BYTES);

/* These adjacent fields guard the record boundaries and used widths. */
_Static_assert(PC_DISPLAY_CLIENT+sizeof(Rect)==PC_DISPLAY_LEFT,"client");
_Static_assert(PC_DISPLAY_REGION+sizeof(Rect)==PC_DISPLAY_LIMIT,"presentation");
_Static_assert(PC_DISPLAY_LOGICAL+sizeof(Rect)==PC_DISPLAY_ENUMERATED,"logical");
_Static_assert(PC_DISPLAY_ENUMERATED+DI_RECORDS*sizeof(Enumerated)==PC_DISPLAY_MENU,"modes");
_Static_assert(PC_DISPLAY_SOURCE_X+4==PC_DISPLAY_SOURCE_Y,"paired offsets");
_Static_assert(PC_DISPLAY_RENDERER==0x511f90 && PC_DISPLAY_GLIDE==0x511fa4 &&
               PC_DISPLAY_THRASH==0x511fe4,"software selector");

int main(void) {
    for (uint32_t i=0;i<=DI_MODES;i++) {
        assert(pc_display_mode(i)==0x487080+i*sizeof(Mode));
    }
    assert(pc_display_mode(UINT32_MAX)==0x487080-sizeof(Mode));
    assert(pc_display_mode(0x40000000u)==pc_display_mode(0));
    PcDisplaySlots front=pc_display_slots(1),back=pc_display_slots(0);
    assert(front.object==0x4a002c && front.pitch==0x511f7c && front.bits==0x511f4c);
    assert(back.object==0x4a0030 && back.pitch==0x511f98 && back.bits==0x511f64);
    return 0;
}
