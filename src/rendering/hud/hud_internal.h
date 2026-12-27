#ifndef FC_HUD_INTERNAL_H
#define FC_HUD_INTERNAL_H
#include "hud.h"
#include "platform/records.h"
#include "rendering/rewrite_draw_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/player/player_state.h"
#include "rendering/opengl/wide.h"

static inline uint32_t fc_hud_i8(uint32_t position) {
    return (uint32_t)(int8_t)fc_get_u8(position);
}

static inline uint32_t fc_hud_i16(uint32_t position) {
    return (uint32_t)(int16_t)fc_get_u16(position);
}

static inline uint32_t fc_hud_packet(void) {
    uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
    fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    return packet;
}

enum { RADAR_COLOURS=0x50e380, RADAR_Z=0x4a2c38, RADAR_X=0x4a2c3c,
       RADAR_COS=0x4a2c40, RADAR_SIN=0x4a2c44, PLAYER_TRACKING=PC_PLAYER_TRACKING,
       TRACKING_MODES=164, TRACKING_COLOURS=168, TRACKING_POSITIONS=176 };
void fc_draw_reticle(uint32_t actor);
void fc_map_marks(uint32_t actor);
enum { RADAR_LOW_Z=0x4a3ae8, RADAR_HIGH_Z=0x4a3aec, RADAR_LOW_X=0x4a3af0,
       RADAR_HIGH_X=0x4a3af4, RADAR_SCALE_Z=0x4a3af8, RADAR_SCALE_X=0x4a3afc };
typedef struct { uint32_t z,x; } FcRadarPoint;
FcRadarPoint fc_radar_map(uint32_t z,uint32_t x);
void fc_radar_square(FcRadarPoint point,uint32_t offset,uint32_t colour);
uint32_t fc_text_width(const char *text);
void fc_draw_number(uint32_t value,uint32_t x,uint32_t y,uint16_t ink);
void fc_meter_icon(uint32_t icon,int flash,uint32_t x,uint32_t y);
void fc_meter_bar(uint32_t x,uint32_t y,uint32_t height,
                  uint32_t red,uint32_t green,uint32_t blue,int flash);
#endif
