/* The tactical view covers 24 tile intervals in X and 16 or 32 in Z.
   Section coordinates, radar cells and bounds are ordered Z then X. */
#include "hud_internal.h"
#include "native_tactical.h"
#include "rendering/models/glow.h"
#include "rendering/models/native_packed.h"
#include "rendering/view/terrain.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/view/rewrite_terrain_packet.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/missions/native_progression.h"
#include "math/native_vector.h"

enum { TILE_SPAN=8192, SECTION_TILES=16, VIEW_HEIGHT=24*TILE_SPAN };

static void clamp_center(uint32_t center,uint32_t half_width) {
    uint32_t z=fc_get_u32(center+8),x=fc_get_u32(center),pad=half_width-0x4000;
    int32_t low=fc_get_u32(PC_TERRAIN_LOW_Z)+pad,high=fc_get_u32(PC_TERRAIN_HIGH_Z)-pad;
    if ((int32_t)z<low) fc_set_u32(center+8,low);
    else if ((int32_t)z>high) fc_set_u32(center+8,high);
    low=fc_get_u32(PC_TERRAIN_LOW_X)+0x14000;
    high=fc_get_u32(PC_TERRAIN_HIGH_X)-0x14000;
    if ((int32_t)x<low) fc_set_u32(center,low);
    else if ((int32_t)x>high) fc_set_u32(center,high);
}

static void tile_faces(uint32_t section,uint32_t tile,uint32_t x,uint32_t y,uint16_t xy[8]) {
    uint32_t base=section+3*(tile+(tile>>4)+4);
    uint16_t entry=fc_get_u16(section+PC_TERRAIN_TILE_DIRECTORY+2*tile);
    uint32_t stream=section+PC_TERRAIN_SECTION_HEADER+(entry>>4);
    for (unsigned i=0;i<(entry&15u);i++) {
        uint32_t command=fc_get_u32(stream+4*i);
        unsigned face=(command>>15)&127;
        if (face>70) return;
        uint32_t heights=0;
        for (unsigned j=0;j<4;j++)
            heights+=fc_hud_i8(base+fc_get_u8(PC_TERRAIN_FACE_CORNERS+4*face+j));
        unsigned shape=fc_get_u8(PC_TERRAIN_FACE_CLASSES+face)>>3;
        fc_radar_vertices(x,y,shape,xy);
        uint32_t packet=fc_hud_packet();
        fc_set_u32(packet,1024-heights);
        fc_tactical_material(packet,section,command,tile,xy);
    }
}

static void terrain(FcRadarPoint origin,unsigned width) {
    uint32_t first_z=fc_asr32(origin.z,13),first_x=fc_asr32(origin.x,13);
    int32_t last_row=fc_asr32(first_x+24,4),last_column=fc_asr32(first_z+width,4);
    /* A triangle leaves its unused fourth pair at the previous quad. */
    uint16_t xy[8]={0};
    for (int32_t row=(int32_t)fc_asr32(first_x,4);row<=last_row;row++) {
        for (int32_t col=(int32_t)fc_asr32(first_z,4);col<=last_column;col++) {
            uint32_t grid=fc_get_u32(PC_TERRAIN_GRID);
            uint32_t stride=fc_get_u32(grid+PC_TERRAIN_WIDTH);
            uint32_t descriptor=fc_get_u32(grid+pc_terrain_cell_offset(row,col,stride));
            uint32_t section=fc_get_u32(fc_get_u32(PC_TERRAIN_SECTIONS)+pc_terrain_section_offset(descriptor));
            fc_terrain_section_effects(section);
            for (unsigned i=0;i<SECTION_TILES;i++) {
                uint32_t x=SECTION_TILES*(uint32_t)row+i-first_x;
                /* The final selected section can include row 25. */
                if (x>25) continue;
                uint32_t y=fc_asr32((x*TILE_SPAN-(origin.x&(TILE_SPAN-1)))*80,15);
                for (unsigned j=0;j<SECTION_TILES;j++) {
                    uint32_t z=SECTION_TILES*(uint32_t)col+j-first_z;
                    if (z>width) continue;
                    uint32_t screen_x=fc_asr32((z*TILE_SPAN-(origin.z&(TILE_SPAN-1)))*80,15);
                    tile_faces(section,SECTION_TILES*i+j,screen_x,y,xy);
                }
            }
        }
    }
}

static void arrow(uint32_t actor,uint32_t shape,uint32_t style,FcRadarPoint low,int player) {
    uint32_t frame=fc_hud_i16(shape+PC_SHAPE_FRAME);
    uint32_t model=fc_get_u32(shape+PC_SHAPE_MODEL);
    uint32_t box=pc_contact_boxes(fc_get_u32(model+PC_MODEL_CONTACT_BOXES),frame);
    uint32_t x=fc_hud_i16(box),z=fc_hud_i16(box+4);
    uint32_t dx=fc_hud_i16(box+6),dz=fc_hud_i16(box+10);
    if (player) { dx*=3; dz*=3; }
    uint16_t corners[4][4]={{0}};
    for (unsigned i=0;i<4;i++) {
        corners[i][0]=i==1 || i==2?x+dx:x-dx;
        corners[i][1]=fc_get_u16(box+2);
        corners[i][2]=i<2?z+dz:z-dz;
    }
    uint32_t points[4][3],heights=0;
    fc_model_batch(FC_MODEL_WORLD,fc_game_pointer(actor+PC_ACTOR_BASIS),corners,points,4);
    for (unsigned i=0;i<4;i++) {
        points[i][2]=fc_radar_project(points[i][2]-low.z);
        points[i][0]=fc_radar_project(points[i][0]-low.x);
        heights+=points[i][1];
    }
    uint32_t p=fc_hud_packet();
    uint32_t colour=fc_get_u32(pc_actor_colour_slot(style&31));
    fc_set_u32(p,fc_radar_depth(heights));
    fc_set_u8(p+FC_DRAW_COMMAND,0x53);
    uint32_t a=fc_radar_middle(points[0][2],points[1][2]);
    uint32_t b=fc_radar_middle(points[0][0],points[1][0]);
    fc_set_u16(fc_draw_x(p,0),a);
    fc_set_u16(fc_draw_y(p,0),b);
    for (unsigned i=1;i<3;i++) {
        fc_set_u16(fc_draw_x(p,i),points[i+1][2]);
        fc_set_u16(fc_draw_y(p,i),points[i+1][0]);
    }
    fc_set_u32(fc_draw_colour(p,2),colour);
    fc_set_u32(fc_draw_colour(p,0),(colour>>1)&0x7f7f7f7f);
    fc_set_u32(fc_draw_colour(p,1),colour);
    if (player) {
        uint32_t upper;
        uint32_t text_y=fc_radar_label(b+points[2][0]+points[3][0],&upper);
        uint32_t text_x=fc_radar_label(a+points[2][2]+points[3][2],&upper);
        int assault=fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE)==FC_SESSION_ASSAULT;
        fc_draw_text(fc_game_pointer(PC_TACTICAL_MARKER_TEXT),text_x,text_y,assault?8:0);
    }
}

static void units(FcRadarPoint low,FcRadarPoint high,uint32_t slot) {
    for (uint32_t actor=fc_get_u32(PC_ACTOR_HEAD);actor;actor=fc_get_u32(actor+PC_ACTOR_NEXT)) {
        if ((int32_t)fc_get_u32(actor+PC_ACTOR_ID)<=0) continue;
        unsigned style=fc_get_u8(actor+PC_ACTOR_MARKER_STYLE);
        if (!style || (fc_get_u8(actor+PC_ACTOR_FLAGS)&48) || !fc_get_u32(actor+PC_ACTOR_MODEL)) continue;
        uint32_t z=fc_get_u32(actor+PC_ACTOR_Z),x=fc_get_u32(actor+PC_ACTOR_X);
        unsigned kind=fc_get_u8(actor+PC_ACTOR_CLASS);
        /* A squad square can be the only visible part of an offscreen unit. */
        if ((style&0xe0)==0x40 && kind==FC_CLASS_SQUAD &&
            fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE)==FC_SESSION_ASSAULT) {
            uint32_t offset=slot && fc_get_u8(PC_SPLIT)?100:0;
            fc_radar_square(fc_radar_map(z,x),offset,fc_get_u32(pc_actor_colour_slot(style&31)));
        }
        int player=kind==FC_CLASS_PLAYER;
        uint32_t shape=player?fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_COLLIDER:actor+PC_ACTOR_MODEL;
        uint32_t radius=fc_get_u32(shape+PC_SHAPE_VOLUME_RADIUS)*(player?3:1);
        if ((int32_t)(z+radius)<(int32_t)low.z || (int32_t)(z-radius)>(int32_t)high.z ||
            (int32_t)(x+radius)<(int32_t)low.x || (int32_t)(x-radius)>(int32_t)high.x) continue;
        arrow(actor,shape,style,low,player);
    }
}

static void pings(uint32_t table,FcRadarPoint low,uint32_t width) {
    if (!table) return;
    uint32_t modes=fc_get_u32(table+PC_MARKER_MODES);
    uint32_t radius=(fc_get_u32(PC_MISSION_CLOCK)&255)*2,pad=103*radius;
    for (unsigned i=0;i<PC_MARKER_SLOTS;i++,modes>>=PC_MARKER_MODE_BITS) {
        if (!(modes&PC_MARKER_MAP)) continue;
        uint32_t pair=pc_marker_position(table,i);
        uint32_t z=(fc_hud_i16(pair)<<9)-low.z;
        if (!fc_radar_intersects(z,pad,width+pad)) continue;
        uint32_t x=(fc_hud_i16(pair+2)<<9)-low.x;
        if (!fc_radar_intersects(x,pad,VIEW_HEIGHT+pad)) continue;
        uint16_t point[4]={fc_radar_project(z),fc_radar_project(x),4096,0};
        unsigned index=fc_get_u8(pc_marker_style(table,i))&31;
        fc_draw_glow(FC_GLOW_FAN,point,fc_get_u32(pc_actor_colour_slot(index)),0,32,radius,0xe00,0);
    }
}

static uint32_t extent(uint32_t factor,uint32_t span) {
    return fc_asr32(fc_asr32(factor,8)*span,24);
}

void fc_draw_tactical(uint32_t actor,uint32_t center) {
    unsigned tiles=fc_get_u8(PC_SPLIT)?16:32;
    uint32_t width=tiles*TILE_SPAN;
    clamp_center(center,width/2);
    FcRadarPoint low={fc_get_u32(center+8)-width/2,fc_get_u32(center)-VIEW_HEIGHT/2};
    FcRadarPoint high={low.z+width,low.x+VIEW_HEIGHT};
    fc_set_u8(PC_LIGHT_GRID_CURRENT,255);
    terrain(low,tiles);
    units(low,high,fc_hud_i8(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_INDEX));
    FcRadarPoint box=fc_radar_map(low.z,low.x);
    uint32_t w=extent(fc_get_u32(PC_TERRAIN_SCALE_Z),width);
    uint32_t h=extent(fc_get_u32(PC_TERRAIN_SCALE_X),VIEW_HEIGHT);
    uint32_t x=fc_radar_cell(box.z+w)-w,y=fc_radar_cell(box.x+h)-h;
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    if (fc_get_u8(player+PC_PLAYER_INDEX) && fc_get_u8(PC_SPLIT)) x+=100;
    fc_draw_panel(0x7fff,2*x+6,2*y+6,2*w,2*h,1);
    player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    pings(fc_get_u32(player+PC_PLAYER_TRACKING),low,width);
}
