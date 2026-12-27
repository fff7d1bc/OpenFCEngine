/* One 56-byte draw command in the packet list. A producer can borrow
   an unfinished packet, rewind the cursor or overwrite part of a field.
   These functions only form addresses. Keep each producer's access
   widths, tracing and publication order at its original call sites. */
#ifndef FC_REWRITE_DRAW_LAYOUT_H
#define FC_REWRITE_DRAW_LAYOUT_H
#include <stdint.h>

enum {
    /* Rotates after each submission. The HUD uses it to anchor player two. */
    FC_DRAW_VIEW_INDEX=0x499b24,
    FC_DRAW_RECORDS=0x499b0c, FC_DRAW_SHEETS=0x50dc20, FC_DRAW_CURSOR=0x511dc0,
    FC_DRAW_COMMAND=4, FC_DRAW_FORMAT=5, FC_DRAW_BLEND=6, FC_DRAW_SLOT=7,
    FC_DRAW_UV=8, FC_DRAW_PALETTE=16, FC_DRAW_PIXELS=20,
    FC_DRAW_COLOUR=24, FC_DRAW_XY=40,
    FC_DRAW_PACKET_BYTES=56, FC_DRAW_CAPACITY=5024
};

static inline uint32_t fc_draw_sheet_slot(uint32_t index) {
    return FC_DRAW_SHEETS+4u*index;
}
static inline uint32_t fc_draw_uv(uint32_t packet,unsigned vertex) {
    return packet+FC_DRAW_UV+2u*vertex;
}
static inline uint32_t fc_draw_colour(uint32_t packet,unsigned vertex) {
    return packet+FC_DRAW_COLOUR+4u*vertex;
}
static inline uint32_t fc_draw_x(uint32_t packet,unsigned vertex) {
    return packet+FC_DRAW_XY+4u*vertex;
}
static inline uint32_t fc_draw_y(uint32_t packet,unsigned vertex) {
    return packet+FC_DRAW_XY+4u*vertex+2u;
}
#endif
