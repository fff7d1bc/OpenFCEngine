/* Screen effects may be attached to a single view or to both views.
 * Grid points are stored in three columns and five rows. */
#include "native_world.h"
#include "math/native_vector.h"

FcScreenRange fc_screen_range(uint32_t selector) {
    return (FcScreenRange){selector==1,selector?2:1};
}

uint32_t fc_grid_depth(int16_t tl,int16_t tr,int16_t bl,int16_t br) {
    return fc_shift_signed((uint32_t)(tl+tr+bl+br),2)-384;
}
uint32_t fc_grid_half(uint32_t extent) {
    return (uint32_t)((int32_t)extent/2);
}
uint32_t fc_grid_row(uint32_t offset) {
    return (uint32_t)((int32_t)offset/64)*12;
}

/* Both bounds comparisons include equality. Overshoot is discarded
 * only when changing floors. */
uint32_t fc_lift_height(uint32_t current,uint32_t rate,uint32_t elapsed,int rising) {
    uint32_t step=rate*elapsed;
    return rising?current+step:current-step;
}
int fc_lift_reached(uint32_t value,uint32_t stop,int rising) {
    return rising?(int32_t)value>=(int32_t)stop:(int32_t)value<=(int32_t)stop;
}
uint32_t fc_lift_direction(uint32_t level,uint32_t target) {
    return (int32_t)level>(int32_t)target?2:1;
}
