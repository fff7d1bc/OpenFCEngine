/* PC registry and live 68-byte sprite records. The entry in a spatial
   cell is separate from the effect owner, ribbon leaf or template that
   holds a reference to it. */
#ifndef FC_REWRITE_SPRITE_LAYOUT_H
#define FC_REWRITE_SPRITE_LAYOUT_H
#include "gameplay/rewrite_session_layout.h"

enum {
    FC_SPRITE_CELL_SHIFT=17,
    PC_SPRITE_POOL=0x4a28e0, PC_SPRITE_STRIDE=0x4a28e4, PC_SPRITE_GRID=0x4a28e8,
    PC_SPRITE_TYPE_COUNT=0x4a28ec, PC_SPRITE_BITMAPS=0x4a28f0,
    PC_SPRITE_ANIMATIONS=0x4a28f4, PC_SPRITE_ROWS=0x4a28f8,
    PC_SPRITE_LAST_GC=0x4a28fc, PC_SPRITE_CLOCK=PC_MISSION_CLOCK,
    PC_SPRITE_OWNERS=0x4a13e0,
    PC_PYR_DEFINITIONS=0x4a2bfc, PC_PYR_COUNT=0x4a2c00, PC_PYR_PALETTES=0x4a2c04,
    /* The second page points into the same allocation. Free only the first. */
    PC_PYR_PAGE=0x50e2d8, PC_PYR_PAGE2=0x50e2dc
};

/* PC_SPRITE_BITMAPS points to a signed count followed by Cdcs rows.
   Creation matches the final byte and drawing uses the resulting index. */
enum {
    PC_SPRITE_BITMAP_HEADER=4, PC_SPRITE_BITMAP_BYTES=8,
    PC_SPRITE_BITMAP_U=0, PC_SPRITE_BITMAP_V=1,
    PC_SPRITE_BITMAP_WIDTH=2, PC_SPRITE_BITMAP_HEIGHT=3,
    PC_SPRITE_BITMAP_BANK=4, PC_SPRITE_BITMAP_ID=7
};

/* Sprites and ribbons both follow a sheet slot to this source record.
   The outgoing draw packet has its own format, pixels and palette fields. */
enum {
    PC_SPRITE_SHEET_FORMAT=36, PC_SPRITE_SHEET_PIXELS=40, PC_SPRITE_SHEET_PALETTE=48
};

/* Creation reads a template from an archive or an effect's scratch
   frame. Only the animation path consumes the trailing signed interval.
   The template stores XYZ. The insert call takes X, Z, then Y. */
enum {
    PC_SPRITE_TEMPLATE_X=8, PC_SPRITE_TEMPLATE_Y=12, PC_SPRITE_TEMPLATE_Z=16,
    PC_SPRITE_TEMPLATE_FLAGS=20, PC_SPRITE_TEMPLATE_TYPE=21, /* u8, i8 */
    PC_SPRITE_TEMPLATE_ELEVATION=22,                         /* i16 */
    PC_SPRITE_TEMPLATE_WIDTH=24, PC_SPRITE_TEMPLATE_HEIGHT=26,
    PC_SPRITE_TEMPLATE_YAW=28, PC_SPRITE_TEMPLATE_PITCH=30, PC_SPRITE_TEMPLATE_ROLL=32,
    PC_SPRITE_TEMPLATE_FLOOR=34,                             /* i8 */
    PC_SPRITE_TEMPLATE_RED=35, PC_SPRITE_TEMPLATE_GREEN=36, PC_SPRITE_TEMPLATE_BLUE=37,
    PC_SPRITE_TEMPLATE_INTERVAL=40
};

/* A negative material key selects animation. The clock and interval
   fields are only initialized for such keys. Visible geometry uses
   five padded points or an alternate billboard view of the same bytes. */
enum {
    PC_SPRITE_KEY=0, PC_SPRITE_CELL=2,     /* i16 */
    PC_SPRITE_EXPIRY=4,                    /* i32, negative means permanent */
    PC_SPRITE_FLAGS=8, PC_SPRITE_RED=9, PC_SPRITE_GREEN=10, PC_SPRITE_BLUE=11,
    PC_SPRITE_STARTED=12, PC_SPRITE_INTERVAL=16,
    PC_SPRITE_MASK=18, PC_SPRITE_BOUND=20,
    PC_SPRITE_POINTS=24, PC_SPRITE_POINT_BYTES=8,
    PC_SPRITE_X=PC_SPRITE_POINTS, PC_SPRITE_Y=26, PC_SPRITE_Z=28,
    PC_SPRITE_WIDTH=32, PC_SPRITE_HEIGHT=34, PC_SPRITE_ANGLE=36,
    PC_SPRITE_NEXT=64, PC_SPRITE_BYTES=68, PC_SPRITE_CAPACITY=384
};
_Static_assert(PC_SPRITE_POINTS+5*PC_SPRITE_POINT_BYTES==PC_SPRITE_NEXT &&
               PC_SPRITE_NEXT+4==PC_SPRITE_BYTES,
               "the cell link follows the five points and ends the record");
#endif
