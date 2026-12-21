#ifndef FC_NATIVE_HUDSVC_H
#define FC_NATIVE_HUDSVC_H
#include <stdint.h>

enum { FC_HUD_PALETTE_SIZE=16, FC_HUD_PALETTE_LIMIT=20 };
void fc_hud_palette(uint16_t output[FC_HUD_PALETTE_SIZE],unsigned red,unsigned green,unsigned blue,int rgb565);

/* Drawing scales the pen origin once. Measuring converts the accumulated
   advances instead. Signed high products truncate after 32-bit wrapping. */
uint32_t fc_hud_origin(uint32_t position,unsigned mode,int vertical);
uint32_t fc_hud_width(uint32_t advances,unsigned mode);

typedef struct FcHudChannel {
    uint32_t bright,shade;
} FcHudChannel;
FcHudChannel fc_hud_channel(uint32_t intensity,int dimmed);

/* A nearby point is hidden in a square around the observer. */
int fc_hud_show_bearing(uint32_t dz,uint32_t dx);
uint32_t fc_hud_radar_center(unsigned player,int split);

enum { FC_HUD_MARK_LIMIT=0x25555 };
int fc_hud_mark_visible(unsigned color,unsigned blink);
uint32_t fc_hud_plot_axis(uint32_t value);

enum { FC_HUD_HIDE_RETICLE=1u<<24, FC_HUD_TARGET_CLIPPED=1,
       FC_HUD_TARGET_SIZE=16, FC_HUD_SIGHT_NEAR=1024 };
typedef struct { uint32_t key,relative; } FcSightDepth;
uint32_t fc_hud_sight_axis(uint32_t world,uint32_t eye);
uint32_t fc_hud_target_corner(int16_t projected);
FcSightDepth fc_hud_sight_depth(int16_t muzzle,int16_t impact);
#endif
