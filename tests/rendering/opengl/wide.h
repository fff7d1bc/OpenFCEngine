#ifndef FC_PC_WIDE_H
#define FC_PC_WIDE_H
#include <stdint.h>

/* Renderer policy, supplied by scene.c: off, 16:9 or 16:10. */
int fc_scene_wide(void);             /* quarter pixels added per side of this camera */

int fc_wide_hud_side(uint32_t merged_packet);
int fc_wide_running(void);           /* auxiliary calls: bypass trace observers */

/* A returned original head means the frame fell back to the original arena. */
uint32_t fc_wide_head(uint32_t stock_head);
void fc_wide_close(void);            /* after the last GPU consumption */
#endif
