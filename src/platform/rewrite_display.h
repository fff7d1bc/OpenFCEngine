/* The private Windows host supplies a software surface to the original
 * display flow. The enhanced renderer operates downstream. Preserve the
 * saved preference read, but never let recovery re-enable a missing driver.
 * The two backend bytes are independent of the mode word on resume. */
#ifndef FC_REWRITE_DISPLAY_H
#define FC_REWRITE_DISPLAY_H
#include "platform/records.h"

static inline void fc_select_software_display(void) {
    if (fc_get_u32(0x511f90)) fc_set_u32(0x511f90,0);
    if (fc_get_u8(0x511fa4)) fc_set_u8(0x511fa4,0);
    if (fc_get_u8(0x511fe4)) fc_set_u8(0x511fe4,0);
}

#endif
