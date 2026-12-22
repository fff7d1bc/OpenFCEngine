/* Rates use the original fixed-point simulation units. Preserve the
 * different rounding of acceleration (toward zero) and motion (down). */
#include "native_fragment.h"

uint32_t fc_piece_fraction(uint32_t word,uint32_t span) {
    return ((word&4095)*span)>>12;
}
uint32_t fc_piece_acceleration(uint32_t product) {
    return 0u-(uint32_t)((int32_t)product/100);
}
uint32_t fc_piece_rate(uint32_t component,uint32_t factor) {
    return fc_shift_signed(component*factor,8);
}
uint32_t fc_piece_velocity(uint32_t acceleration,uint32_t step) {
    return fc_shift_signed(fc_shift_signed(acceleration,2)*fc_shift_signed(step,2),12);
}
