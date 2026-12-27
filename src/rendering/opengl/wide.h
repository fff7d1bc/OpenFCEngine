#ifndef FC_PC_WIDE_H
#define FC_PC_WIDE_H
#include <stdint.h>
#include "rendering/view/project_points.h"

/* Renderer policy, supplied by scene.c: off, 16:9 or 16:10. */
int fc_scene_wide(void);             /* quarter pixels added per side of this camera */

void fc_wide_terrain(uint32_t z,uint32_t x,uint32_t table,const uint32_t basis[9]);
int fc_wide_model(uint32_t instance,const void *attributes,uint32_t groups);
/* Optional destination for the display camera's horizontal clip bits.
   The game always receives its original projection. */
uint8_t *fc_wide_model_columns(const uint8_t *clips,unsigned count,unsigned *margin);
/* First private packet of a wide-only fan, or zero on rejection. */
uint32_t fc_wide_glow(uint32_t instance,const FcProjectedPoint *view);
/* Save an already projected particle rejected by the PC horizontal bound. */
void fc_wide_cloud(uint32_t cloud,uint32_t cell,const FcProjectedPoint *projected,uint8_t flag);
/* Mark a HUD producer transition before arena sorting. Tags ±1 follow
   Edge HUD. Tags ±2 pin both parts of the split radio and the divider.
   No original packet bytes, cursors or renderer state are modified. */
void fc_wide_hud_next(int side);
int fc_wide_hud_side(uint32_t merged_packet);
void fc_wide_capture(int full_width);
int fc_wide_running(void);           /* auxiliary calls: bypass trace observers */
int fc_wide_margin(void);            /* nonzero only during auxiliary work */
uint32_t fc_wide_horizontal(uint32_t value);
int fc_wide_packet_room(void);       /* guard terrain and model writers */
int fc_wide_fan_room(uint32_t cap);  /* reserve a whole radial fan */

/* Record geometry before sorting and borrow it only until the HD decode. */
void fc_wide_face_depth(uint32_t packet,uint32_t a,uint32_t b,uint32_t c,uint32_t d,uint32_t bias);
void fc_wide_fragment_depth(uint32_t packet,uint32_t attachment,const FcProjectedPoint *points,unsigned corners);
void fc_wide_flash_depth(uint32_t first,uint32_t end,uint32_t instance,int depth);
const struct fc_impact_pass *fc_wide_impacts(int expanded);

/* GPU only. The original software head/arena are never changed. Map both
   world_begin and world_end through address(), after selecting the head.
   Boundaries must be outside all replaced ranges. Zero stays zero.
   A returned original head means the frame fell back to the original arena. */
uint32_t fc_wide_head(uint32_t stock_head);
uint32_t fc_wide_address(uint32_t original);
void fc_wide_close(void);            /* after the last GPU consumption */
#endif
