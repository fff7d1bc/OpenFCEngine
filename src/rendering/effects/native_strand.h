#ifndef FC_NATIVE_STRAND_H
#define FC_NATIVE_STRAND_H
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t midpoint,depth,width,dx,dy;
} FcLineGeometry;
uint32_t fc_line_duration(uint32_t distance,uint32_t span,uint32_t speed);
uint32_t fc_line_velocity(uint32_t speed,uint32_t component);
FcLineGeometry fc_line_geometry(uint32_t start,uint32_t end,int16_t near_z,int16_t far_z,
                                int16_t thickness);

enum {
    FC_STRAND_RETIRE_WHEN_EMPTY=1, FC_STRAND_PERIODIC=2, FC_STRAND_ATTACHED=8,
    FC_STRAND_ARMED=0x0800, FC_STRAND_MARKED=0x1000, FC_STRAND_KEEP_LIT=0x2000,
    FC_STRAND_HIDDEN=0x4000, FC_STRAND_REGENERATE=0x8000
};
/* Act once on the flags seen at the start of this visit. A mark from
   the update takes effect when the list is serviced again. */
enum FcStrandService { FC_STRAND_ARM, FC_STRAND_STEP, FC_STRAND_FREE };
static inline enum FcStrandService fc_strand_service(uint16_t flags) {
    if (flags&FC_STRAND_MARKED) return FC_STRAND_FREE;
    return flags&FC_STRAND_ARMED?FC_STRAND_STEP:FC_STRAND_ARM;
}

static inline uint16_t fc_strand_countdown(uint16_t timer,uint32_t elapsed) {
    return (uint16_t)(timer-elapsed);
}
static inline bool fc_strand_reload_due(uint16_t stored) {
    return (int16_t)stored<0;
}
uint32_t fc_strand_decrement(uint16_t rate,uint32_t elapsed);
uint32_t fc_strand_channel(uint32_t color,uint32_t decrement);

/* An even draw can veto a periodic refresh before the per-row check.
   Only a row passing both checks can consume a repeat. */
static inline uint8_t fc_strand_draw_veto(uint32_t draw) {
    return draw&1?0:FC_STRAND_PERIODIC;
}
static inline bool fc_strand_refresh_row(uint16_t flags,bool contributes) {
    return !contributes || !(flags&FC_STRAND_KEEP_LIT);
}
typedef struct {
    uint16_t flags;
    uint8_t remaining;
    bool consumed,generate;
} FcStrandRepeat;
FcStrandRepeat fc_strand_repeat(uint16_t flags,int8_t count);
static inline bool fc_strand_should_retire(uint16_t flags,bool contributes) {
    return !contributes && (flags&FC_STRAND_RETIRE_WHEN_EMPTY);
}

uint32_t fc_strand_motion(uint32_t delta,uint32_t elapsed);

typedef struct {
    uint32_t x,y,span;
} FcStrandOffset;
uint32_t fc_strand_width_step(int16_t from,int16_t to,uint32_t points);
uint32_t fc_strand_projected_width(uint32_t width,int16_t depth);
FcStrandOffset fc_strand_offset(int16_t x,int16_t y,uint32_t width);
#endif
