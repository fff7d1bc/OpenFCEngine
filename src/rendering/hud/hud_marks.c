/* Bearings, authored indicators and weapon sights. */
#include "hud_internal.h"
#include "native_hudsvc.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/native_packed.h"
#include "rendering/view/project_points.h"
#include "rendering/view/native_viewclip.h"
#include "rendering/view/rewrite_view_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/physics/terrain_ray.h"
#include "math/native_vector.h"
#include "math/rewrite_angles.h"

enum { HEADING_SHAPE=0x48c5d0, HEADING_Y=0x1e0000, TARGET_SHEET=8 };

static uint32_t line_packet(uint8_t kind,uint32_t colour) {
    uint32_t packet=fc_hud_packet();
    fc_set_u32(packet,0);
    fc_set_u8(packet+FC_DRAW_COMMAND,kind);
    fc_set_u32(packet+FC_DRAW_COLOUR,colour);
    return packet;
}

static void heading(uint32_t center,uint32_t phase,uint32_t colour) {
    uint32_t sine,cosine;
    fc_sincos(phase,pc_quarter_wave(),&sine,&cosine);
    uint32_t p=line_packet(0x32,colour);
    for (unsigned i=0;i<2;i++) {
        uint32_t distance=i?30:24;
        fc_set_u16(fc_draw_x(p,i),fc_asr32(center+distance*cosine,13));
        fc_set_u16(fc_draw_y(p,i),fc_asr32(HEADING_Y+distance*sine,13));
    }
}

static void arrow(uint32_t center,uint32_t phase,uint32_t colour) {
    uint32_t sine,cosine;
    fc_sincos(phase,pc_quarter_wave(),&sine,&cosine);
    uint32_t p=line_packet(0x33,colour);
    for (unsigned i=0;i<3;i++) {
        uint32_t vertex=HEADING_SHAPE+4*i;
        uint32_t x=cosine*fc_hud_i16(vertex)-sine*fc_hud_i16(vertex+2);
        fc_set_u16(fc_draw_x(p,i),fc_asr32(center+x,13));
        uint32_t y=sine*fc_hud_i16(vertex)+cosine*fc_hud_i16(vertex+2);
        fc_set_u16(fc_draw_y(p,i),fc_asr32(HEADING_Y+y,13));
    }
}

static int bearing(uint32_t actor,uint32_t z,uint32_t x,uint32_t *angle) {
    uint32_t dz=z-fc_get_u32(actor+PC_ACTOR_Z),dx=x-fc_get_u32(actor+PC_ACTOR_X);
    if (!fc_hud_show_bearing(dz,dx)) return 0;
    uint32_t phase=fc_asr32(fc_heading(dz,dx,pc_bearing_knots()),12);
    *angle=phase-fc_hud_i16(actor+PC_ACTOR_HEADING)-1024;
    return 1;
}

static uint32_t tracking(uint32_t actor) {
    return fc_get_u32(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_TRACKING);
}

static void compass(uint32_t actor) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint8_t slot=fc_get_u8(player+PC_PLAYER_INDEX);
    uint32_t center=fc_hud_radar_center(slot,slot==1 && fc_get_u8(PC_SPLIT));
    heading(center,0xfffff800u-fc_hud_i16(actor+PC_ACTOR_HEADING),0xf8f8f800);
    uint32_t angle;
    if ((int32_t)fc_get_u32(PC_PLAYER_COUNT)>1 && !fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE)) {
        uint32_t index=fc_hud_i8(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_INDEX);
        uint32_t other=fc_get_u32(PC_PLAYER_ACTORS+4-4*index);
        if (bearing(actor,fc_get_u32(other+PC_ACTOR_Z),fc_get_u32(other+PC_ACTOR_X),&angle))
            heading(center,angle,0xf80000);
    }
    if (!(fc_get_u32(PC_MISSION_CLOCK)&0x180)) return;
    uint32_t table=tracking(actor);
    if (!table) return;
    uint32_t modes=fc_get_u32(table+PC_MARKER_MODES);
    for (unsigned i=0;i<PC_MARKER_SLOTS;i++,modes>>=PC_MARKER_MODE_BITS) {
        if (!(modes&PC_MARKER_COMPASS)) continue;
        uint32_t p=pc_marker_position(table,i);
        if (!bearing(actor,fc_hud_i16(p)<<9,fc_hud_i16(p+2)<<9,&angle)) continue;
        unsigned colour=fc_get_u8(pc_marker_style(table,i))&31;
        arrow(center,angle,fc_get_u32(pc_actor_colour_slot(colour)));
    }
}

static void dot(uint32_t p,uint32_t x,uint32_t y) {
    fc_set_u32(p,0);
    fc_set_u8(p+FC_DRAW_COMMAND,0xbd);
    fc_set_u8(p+FC_DRAW_BLEND,1);
    fc_set_u16(fc_draw_x(p,0),x+53);
    fc_set_u16(fc_draw_y(p,0),y+58);
    uint32_t sheet=fc_get_u32(fc_draw_sheet_slot(9));
    fc_set_u32(p+FC_DRAW_PALETTE,fc_get_u32(sheet+48)+0x4000);
    fc_set_u8(p+FC_DRAW_FORMAT,(fc_get_u32(sheet+36)>>16)&15);
    fc_set_u8(p+FC_DRAW_SLOT,9);
    fc_set_u32(p+FC_DRAW_PIXELS,fc_get_u32(sheet+40));
    fc_set_u8(p+FC_DRAW_UV,128);
    fc_set_u8(p+FC_DRAW_UV+1,201);
    fc_set_u8(p+FC_DRAW_UV+2,3);
    fc_set_u8(p+FC_DRAW_UV+3,3);
}

static void shape(uint32_t p,uint32_t x,uint32_t y,unsigned kind) {
    static const uint8_t triangle[][2]={{56,56},{64,64},{48,64}};
    static const uint8_t diamond[][2]={{56,54},{62,60},{56,66},{50,60}};
    const uint8_t (*points)[2]=kind==1?triangle:diamond;
    unsigned count=kind==1?3:4;
    fc_set_u32(p,0);
    fc_set_u8(p+FC_DRAW_COMMAND,count);
    for (unsigned i=0;i<count;i++) {
        fc_set_u16(fc_draw_x(p,i),4*(x+points[i][0]));
        fc_set_u16(fc_draw_y(p,i),4*(y+points[i][1]));
    }
}

static void mark(uint32_t x,uint32_t z,unsigned style,uint32_t offset,uint32_t blink) {
    unsigned colour=style&31;
    if (!fc_hud_mark_visible(colour,blink)) return;
    uint32_t dz=z-fc_get_u32(RADAR_Z);
    if ((int32_t)(dz>>31?0-dz:dz)>FC_HUD_MARK_LIMIT) return;
    uint32_t dx=x-fc_get_u32(RADAR_X);
    if ((int32_t)(dx>>31?0-dx:dx)>FC_HUD_MARK_LIMIT) return;
    FcApproximation distance=fc_distance2(dx,dz);
    if ((int32_t)(distance.major+distance.correction)>FC_HUD_MARK_LIMIT) return;
    uint32_t sine=fc_get_u32(RADAR_SIN),cosine=fc_get_u32(RADAR_COS);
    uint32_t screen_y=fc_hud_plot_axis(fc_fixed_product(dz,sine)+fc_fixed_product(dx,cosine));
    uint32_t screen_x=fc_hud_plot_axis(fc_fixed_product(dz,cosine)-fc_fixed_product(dx,sine))+2*offset;
    uint32_t packet=fc_hud_packet();
    fc_set_u32(packet+FC_DRAW_COLOUR,fc_get_u32(pc_actor_colour_slot(colour)));
    if (style>>5) shape(packet,screen_x,screen_y,style>>5);
    else dot(packet,screen_x,screen_y);
}

void fc_map_marks(uint32_t actor) {
    compass(actor);
    uint32_t data=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t offset=fc_get_u8(data+PC_PLAYER_INDEX)==1 && fc_get_u8(PC_SPLIT)?102:2;
    uint32_t blink=fc_get_u32(PC_MISSION_CLOCK)&128;
    int32_t count=fc_get_u32(PC_ACTIVE_COUNT);
    for (int32_t i=0;i<count;i++) {
        uint32_t unit=fc_get_u32(PC_ACTIVE_SLOTS+4u*i);
        if ((int32_t)fc_get_u32(unit+PC_ACTOR_ID)<=0) continue;
        unsigned style=fc_get_u8(unit+PC_ACTOR_MARKER_STYLE);
        if (!style || (fc_get_u8(unit+PC_ACTOR_FLAGS)&0x30)) continue;
        mark(fc_get_u32(unit+PC_ACTOR_X),fc_get_u32(unit+PC_ACTOR_Z),style,offset,blink);
    }
    uint32_t table=tracking(actor);
    if (!table) return;
    uint32_t modes=fc_get_u32(table+PC_MARKER_MODES);
    for (unsigned i=0;i<PC_MARKER_SLOTS;i++,modes>>=PC_MARKER_MODE_BITS) {
        if (!(modes&PC_MARKER_RADAR)) continue;
        uint32_t p=pc_marker_position(table,i);
        mark(fc_hud_i16(p+2)<<9,fc_hud_i16(p)<<9,fc_get_u8(pc_marker_style(table,i)),offset,blink);
    }
}

static void target_sprite(const int16_t target[4]) {
    uint32_t p=fc_hud_packet();
    fc_set_u32(p,0);
    fc_set_u8(p+FC_DRAW_COMMAND,0x8d);
    fc_set_u8(p+FC_DRAW_BLEND,1);
    fc_set_u8(p+FC_DRAW_UV,0);
    fc_set_u8(p+FC_DRAW_UV+1,0xd2);
    fc_set_u8(p+FC_DRAW_UV+3,FC_HUD_TARGET_SIZE);
    fc_set_u8(p+FC_DRAW_UV+2,FC_HUD_TARGET_SIZE);
    fc_set_u16(fc_draw_x(p,0),fc_hud_target_corner(target[0]));
    fc_set_u8(p+FC_DRAW_FORMAT,7);
    fc_set_u16(fc_draw_y(p,0),fc_hud_target_corner(target[1]));
    uint32_t sheet=fc_get_u32(fc_draw_sheet_slot(TARGET_SHEET));
    fc_set_u32(p+FC_DRAW_PALETTE,fc_get_u32(sheet+48)+0x4000);
    fc_set_u8(p+FC_DRAW_SLOT,TARGET_SHEET);
    fc_set_u32(p+FC_DRAW_PIXELS,fc_get_u32(sheet+40));
}

void fc_draw_reticle(uint32_t actor) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t target=fc_get_u32(player+PC_PLAYER_TARGET);
    if (!target || (fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_HUD_HIDE_RETICLE)) return;

    /* Only the last point controls sprite suppression. A ray miss keeps
       the original aim point as the line end. */
    uint32_t position[3][3];
    memcpy(position[2],fc_game_pointer(target+PC_ACTOR_BOUND_CENTER),sizeof position[2]);
    fc_model_socket(fc_get_u32(actor+PC_ACTOR_PROXY)+PC_ACTOR_MODEL,0,position[0]);
    if (!fc_cast_player_beam(position[0],position[2],position[1]))
        memcpy(position[1],position[2],sizeof position[1]);
    uint32_t view=fc_get_u32(PC_VIEW);
    int16_t points[3][4]={{0}};
    for (unsigned i=0;i<3;i++) {
        for (unsigned j=0;j<3;j++)
            points[i][j]=fc_hud_sight_axis(position[i][j],fc_get_u32(view+PC_VIEW_EYE+4*j));
    }
    fc_model_batch(FC_MODEL_VECTOR,fc_game_pointer(view+PC_VIEW_MATRIX),points,points,3);
    uint8_t clips[3];
    fc_project_points(points,clips,3);
    if (clips[2]&FC_HUD_TARGET_CLIPPED) return;
    target_sprite(points[2]);
    if (!fc_clip_packed_line(points[0],points[1],fc_get_u8(PC_SPLIT))) return;
    FcSightDepth depth=fc_hud_sight_depth(points[0][2],points[1][2]);
    uint32_t packet=fc_hud_packet();
    fc_set_u8(packet+FC_DRAW_COMMAND,0x3a);
    fc_set_u8(packet+FC_DRAW_BLEND,2);
    fc_set_u32(packet,depth.key);
    for (unsigned i=0;i<2;i++) {
        fc_set_u16(fc_draw_x(packet,i),points[i][0]);
        fc_set_u16(fc_draw_y(packet,i),points[i][1]);
    }
    fc_set_u32(packet+FC_DRAW_COLOUR,0x2000);
}
