/* The rotating radar and the tactical overview share a 54-cell map.
   Authored map positions store Z before X. */
#include "hud_internal.h"
#include "native_tactical.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/view/native_terrain_material.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "math/rewrite_angles.h"

FcRadarPoint fc_radar_map(uint32_t z,uint32_t x) {
    if (!fc_get_u32(PC_TERRAIN_GRID)) return (FcRadarPoint){0};
    uint32_t first=fc_radar_value(z,fc_get_u32(PC_TERRAIN_LOW_Z),fc_get_u32(PC_TERRAIN_SCALE_Z));
    uint32_t second=fc_radar_value(x,fc_get_u32(PC_TERRAIN_LOW_X),fc_get_u32(PC_TERRAIN_SCALE_X));
    return (FcRadarPoint){fc_radar_cell(first),fc_radar_cell(second)};
}

void fc_radar_square(FcRadarPoint point,uint32_t offset,uint32_t colour) {
    uint32_t packet=fc_hud_packet();
    fc_set_u32(packet,0);
    fc_set_u8(packet+FC_DRAW_COMMAND,0x35);
    fc_set_u32(packet+FC_DRAW_COLOUR,colour);
    fc_set_u16(fc_draw_x(packet,0),2*(point.z+offset)+6);
    fc_set_u16(fc_draw_y(packet,0),2*point.x+6);
    fc_set_u32(fc_draw_x(packet,1),0x40004);
}

static void textured_frame(uint32_t offset) {
    uint32_t packet=fc_hud_packet();
    uint32_t left=offset*8+16;
    fc_set_u32(packet,0);
    fc_set_u8(packet+FC_DRAW_COMMAND,0x8c);
    fc_set_u8(packet+FC_DRAW_BLEND,1);
    for (unsigned i=0;i<4;i++) {
        int right=i==1 || i==2;
        fc_set_u16(fc_draw_x(packet,i),left+(right?448:0));
        fc_set_u16(fc_draw_y(packet,i),i<2?16:464);
        fc_set_u8(fc_draw_uv(packet,i),right?254:142);
        fc_set_u8(fc_draw_uv(packet,i)+1,i<2?1:113);
    }
    uint32_t sheet=fc_get_u32(fc_draw_sheet_slot(10));
    fc_set_u32(packet+FC_DRAW_PALETTE,fc_get_u32(sheet+48)+FC_DRAW_PALETTE_ROW_32);
    fc_set_u8(packet+FC_DRAW_FORMAT,(fc_get_u32(sheet+36)>>16)&15);
    fc_set_u32(packet+FC_DRAW_PIXELS,fc_get_u32(sheet+40));
    fc_set_u8(packet+FC_DRAW_SLOT,10);
    /* Both copies are submitted, including unused fields. */
    memcpy(fc_game_pointer(fc_hud_packet()),fc_game_pointer(packet),FC_DRAW_PACKET_BYTES);
}

static void flat_frame(uint32_t offset) {
    for (unsigned i=0;i<5;i++) {
        uint32_t packet=fc_hud_packet();
        fc_set_u32(packet,0);
        fc_set_u8(packet+FC_DRAW_COMMAND,0x3d);
        fc_set_u8(packet+FC_DRAW_BLEND,1);
        fc_set_u8(packet+FC_DRAW_COLOUR+1,i==4?16:64);
        fc_set_u8(packet+FC_DRAW_COLOUR+2,i==4?24:40);
        fc_set_u8(packet+FC_DRAW_COLOUR+3,i==4?40:0);
        for (unsigned j=0;j<4;j++) {
            uint32_t value=fc_get_u16(pc_radar_rect(i)+2*j);
            fc_set_u16(packet+FC_DRAW_XY+2*j,2*(value+(j?0:offset)));
        }
    }
}

static void player_mark(uint32_t actor,uint32_t offset) {
    FcRadarPoint point=fc_radar_map(fc_get_u32(actor+PC_ACTOR_Z),fc_get_u32(actor+PC_ACTOR_X));
    fc_draw_panel(65535,2*(point.z+offset)+6,2*point.x+6,4,4,0);
}

static void markers(uint32_t actor,uint32_t offset) {
    for (unsigned i=0;i<2;i++) {
        uint32_t player=fc_get_u32(PC_PLAYER_ACTORS+4*i);
        if (!player) break;
        if (!(fc_get_u8(player+PC_ACTOR_FLAGS)&32)) player_mark(player,offset);
    }
    uint32_t captain=fc_get_u32(PC_CAPTAIN_ACTOR);
    if (captain && fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE)==FC_SESSION_ASSAULT)
        player_mark(captain,offset);
    uint32_t table=fc_get_u32(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_TRACKING);
    if (!table) return;
    uint32_t modes=fc_get_u32(table+PC_MARKER_MODES);
    for (unsigned i=0;i<PC_MARKER_SLOTS;i++,modes>>=PC_MARKER_MODE_BITS) {
        if (!(modes&PC_MARKER_MAP)) continue;
        uint32_t p=pc_marker_position(table,i);
        FcRadarPoint point=fc_radar_map(fc_hud_i16(p)<<9,fc_hud_i16(p+2)<<9);
        unsigned colour=fc_get_u8(pc_marker_style(table,i))&31;
        fc_radar_square(point,offset,fc_get_u32(pc_actor_colour_slot(colour)));
    }
}

void fc_draw_radar(uint32_t actor,uint32_t position,uint32_t direction) {
    fc_set_u32(RADAR_X,fc_get_u32(position));
    fc_set_u32(RADAR_Z,fc_get_u32(position+8));
    uint32_t heading=fc_coarse_heading(fc_get_u32(direction+8),fc_get_u32(direction));
    uint32_t phase=0xfffffc00u-(heading<<4);
    fc_sincos(phase,pc_quarter_wave(),fc_game_pointer(RADAR_SIN),fc_game_pointer(RADAR_COS));
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t offset=fc_get_u8(player+PC_PLAYER_INDEX)==1 && fc_get_u8(PC_SPLIT)?100:0;
    if (fc_get_u8(player+PC_PLAYER_SUPPRESS_INPUT)) flat_frame(offset);
    else textured_frame(offset);

    player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    if (fc_get_u8(player+PC_PLAYER_SUPPRESS_INPUT)) markers(actor,offset);
    else if (fc_get_u8(actor+PC_ACTOR_FLAGS)&16) fc_draw_panel(65535,58,58,4,4,0);
}
