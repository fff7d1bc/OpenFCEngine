/* Shared game fields for the PC window and RGB565 drawing surfaces.
   The host controls the actual output resolution independently. */
#ifndef FC_REWRITE_DISPLAY_LAYOUT_H
#define FC_REWRITE_DISPLAY_LAYOUT_H
#include <stdint.h>

/* PC_DISPLAY_REGION is shared. In a window it holds the clipped client
   RECT. Centered fullscreen coordinates include their final pixel. */
enum {
    PC_DISPLAY_MODES=0x487080,
    PC_DISPLAY_SYSTEM=0x49fe98, /* u8, separate buffer */
    PC_DISPLAY_CLIENT=0x49fea0,
    PC_DISPLAY_LEFT=0x49feb0, PC_DISPLAY_TOP=0x49feb4, /* centered offsets */
    PC_DISPLAY_REGION=0x49fed0,
    PC_DISPLAY_DEPTH=0x49fee4,
    PC_DISPLAY_ACTIVE=0x4a0038, /* u8 */
    PC_DISPLAY_SUSPENDED=0x4a0044, /* u8 */
    PC_DISPLAY_SOURCE_X=0x4a0048, PC_DISPLAY_SOURCE_Y=0x4a004c, /* pixels */
    PC_DISPLAY_FULL=0x4a0060, /* u8 */
    PC_DISPLAY_FOCUS=0x4c9874, /* u8 */
    PC_DISPLAY_CLOSING=0x4c988c,
    PC_DISPLAY_DEBUG_TEXT=0x511e50, PC_DISPLAY_DESATURATE=0x511f78, /* u8 */
    PC_DISPLAY_WIDTH=0x511d18, PC_DISPLAY_HEIGHT=0x511d1c, /* pixels */
    PC_DISPLAY_REQUEST=0x511e58, PC_DISPLAY_RGB565=0x511ee0, /* u8 */
    PC_DISPLAY_FRONT_BITS=0x511f4c, PC_DISPLAY_BACK_BITS=0x511f64,
    PC_DISPLAY_FRONT_PITCH=0x511f7c, PC_DISPLAY_BACK_PITCH=0x511f98, /* bytes */
    /* The selector in rewrite_display.h clears the word and two bytes
       independently, including when a display has been suspended. */
    PC_DISPLAY_RENDERER=0x511f90, PC_DISPLAY_GLIDE=0x511fa4, PC_DISPLAY_THRASH=0x511fe4
};

/* Logical PC mode records and client rectangle fields. */
enum {
    PC_MODE_COUNT=11, PC_MODE_WIDTH=0, PC_MODE_HEIGHT=4, PC_MODE_BITS=8, PC_MODE_BYTES=20,
    PC_RECT_LEFT=0, PC_RECT_TOP=4, PC_RECT_RIGHT=8, PC_RECT_BOTTOM=12, PC_RECT_BYTES=16
};

static inline uint32_t pc_display_mode(uint32_t index) {
    return PC_DISPLAY_MODES+PC_MODE_BYTES*index;
}
#endif
