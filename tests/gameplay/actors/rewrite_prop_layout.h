/* PC prop grid and the records shared by creation, updates and scripts. */
#ifndef FC_REWRITE_PROP_LAYOUT_H
#define FC_REWRITE_PROP_LAYOUT_H
#include <stdint.h>

enum {
    PC_PROP_COLUMNS=0x4a13f4, PC_PROP_POOL=0x4a13f8, PC_PROP_GRID=0x4a13fc,
    PC_PROP_ROWS=0x4a1400, PC_PROP_AUDIO=0x4a1408,
    PC_PROP_CELL_HEAD=0, PC_PROP_CELL_STAMP=4, PC_PROP_CELL_BYTES=8
};

static inline uint32_t pc_prop_cell(uint32_t grid,uint32_t index) {
    return grid+index*PC_PROP_CELL_BYTES;
}

/* A prop starts with a model instance, from PC_SHAPE_MODEL through
   PC_SHAPE_DRAW_FLAGS at byte 74. PC_SHAPE_ORIGIN places the model.
   The vector at PC_SHAPE_X holds its transformed bounds center, also
   used for sound. A mission prop starts with a heading and swing
   amplitude in the deadline word. Script command 25 can replace both
   halves and clear FC_PROP_SWING. */
enum {
    PC_PROP_VOICE_SLOT=75,             /* i8, negative when unassigned */
    PC_PROP_FLAGS=76, PC_PROP_ANIM_TICKS=77, /* u8 interval or live countdown */
    PC_PROP_SUBCELLS=78,              /* 4 by 4 mask */
    PC_PROP_DEADLINE=80,              /* i32 mission time */
    PC_PROP_HEADING=PC_PROP_DEADLINE, PC_PROP_AMPLITUDE=PC_PROP_HEADING+2,
    PC_PROP_NUMBER=84,                /* u16 matched by EX_EDIT_PROP */
    PC_PROP_TURN_RATE=86, PC_PROP_SOUND=87,
    PC_PROP_NEXT=88, PC_PROP_BYTES=92
};

#endif
