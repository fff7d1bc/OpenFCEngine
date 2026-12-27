/* Emit the original PC terrain commands in section, tile and face order. */
#include "terrain.h"
#include "native_viewsvc.h"
#include "rewrite_terrain_packet.h"
#include "rewrite_view_layout.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "platform/records.h"
#include "rendering/models/native_modelsvc.h"
#include "rendering/opengl/shadow.h"
#include "rendering/opengl/wide.h"

enum {
    HEIGHT_SAMPLES=12, TILE_OFFSETS=972, TILE_STREAM=1488, FACE_DIRECTIONS=0x48c7c8,
    CORNER_BYTES=FC_TERRAIN_HEIGHTS*PC_POINT_BYTES
};

static void project(uint32_t out,const uint32_t position[3],const uint32_t vertical[3],uint32_t sample) {
    /* Missing and near samples overwrite only the mask. Skipped corners
       do not change any field in the shared point array. */
    fc_set_u8(out+PC_POINT_MASK,1);
    int height=(int8_t)fc_get_u8(sample);
    if (height==INT8_MIN) return;
    uint32_t z=position[2]+fc_shift_signed(vertical[2]*height,8);
    if ((int32_t)z<FC_TERRAIN_NEAR) return;
    uint32_t x=position[0]+fc_shift_signed(vertical[0]*height,8);
    uint32_t y=position[1]+fc_shift_signed(vertical[1]*height,8);
    fc_set_u16(out+PC_POINT_Z,fc_shift_signed(z,4));
    uint32_t scale=fc_view_project_scale(z),center=fc_projection_center(fc_get_u8(PC_SPLIT));
    x=fc_project_component(FC_PROJECT_X,center,x,scale);
    y=fc_project_component(FC_PROJECT_Y,center,y,scale);
    fc_set_u16(out,x);
    fc_set_u16(out+PC_POINT_Y,y);
    fc_set_u8(out+PC_POINT_MASK,fc_view_column_mask(x,center,fc_wide_margin())&fc_view_row_mask(y));
}

static void corners(uint32_t section,uint32_t points,uint32_t origin,uint32_t mask,const uint32_t basis[9]) {
    fc_shadow_section(section,points,origin);
    uint32_t start[3],vertical[3],along[3];
    memcpy(start,fc_game_pointer(origin),sizeof start);
    memcpy(vertical,basis+3,sizeof vertical);
    memcpy(along,basis+6,sizeof along);
    uint32_t previous=0;
    for (unsigned row=0;row<FC_TERRAIN_CORNERS;row++) {
        uint32_t current=fc_terrain_row_bits(mask<<16,row);
        uint32_t visible=current|previous,left=0;
        previous=current;
        /* Both sides of a visible group need its common boundary. The last
           group contributes just the right edge of the section. */
        for (unsigned col=0;col<FC_TERRAIN_CORNERS && (visible||left);col+=FC_TERRAIN_GROUP) {
            FcTerrainRun run=fc_terrain_corner_run(visible,left);
            left=run.right_edge;
            visible<<=1;
            for (unsigned i=0;i<run.count;i++) {
                uint32_t position[3];
                for (unsigned j=0;j<3;j++) position[j]=start[j]+along[j]*(col+i);
                uint32_t index=(row*FC_TERRAIN_CORNERS+col+i)*FC_TERRAIN_HEIGHTS;
                for (unsigned h=0;h<FC_TERRAIN_HEIGHTS;h++,index++)
                    project(points+PC_POINT_BYTES*index,position,vertical,section+HEIGHT_SAMPLES+index);
            }
        }
        for (unsigned j=0;j<3;j++) start[j]+=basis[j];
    }
}

static uint32_t read_field(uint32_t key,unsigned width) {
    return width==4?fc_get_u32(key):width==2?fc_get_u16(key):fc_get_u8(key);
}
static void write_field(uint32_t key,uint32_t value,unsigned width) {
    if (width==4) fc_set_u32(key,value);
    else if (width==2) fc_set_u16(key,value);
    else fc_set_u8(key,value);
}
static const FcTerrainFields fields={read_field,write_field};

static void color(uint32_t packet,unsigned vertex,uint32_t palette,unsigned index) {
    FcTerrainColor c=fc_terrain_color(fc_get_u16(palette+2*index));
    uint32_t key=fc_draw_colour(packet,vertex);
    fc_set_u8(key+1,c.r);
    fc_set_u8(key+2,c.g);
    fc_set_u8(key+3,c.b);
}

static void triangle(uint32_t packet,uint32_t tile,unsigned kind) {
    FcTerrainCell cell=fc_terrain_cell(tile);
    uint32_t first=fc_terrain_first(kind,tile,cell);
    uint32_t third=fc_terrain_third(kind,cell.below,cell.column,cell.right);
    uint32_t second=cell.right|(fc_terrain_lower_middle(kind)?cell.below:cell.row);
    fc_set_u8(fc_draw_colour(packet,0),fc_get_u8(FC_TERRAIN_LIGHTS+first));
    fc_set_u8(fc_draw_colour(packet,2),fc_get_u8(FC_TERRAIN_LIGHTS+third));
    fc_set_u8(fc_draw_colour(packet,1),fc_get_u8(FC_TERRAIN_LIGHTS+second));
}

static void material(uint32_t packet,uint32_t section,uint32_t command,uint32_t tile,
                     const uint16_t *map_xy) {
    FcTerrainFace face=fc_terrain_face(&fields,section,command);
    if (map_xy) fc_set_u8(packet+FC_DRAW_BLEND,1);
    uint32_t word=fc_get_u16(face.material);
    uint32_t uv=fc_terrain_uv(&fields,face.uv,word);
    if (map_xy) {
        for (unsigned i=0;i<8;i++) fc_set_u16(packet+FC_DRAW_XY+2*i,4*map_xy[i]);
    }
    uint32_t sheet=fc_terrain_sheet(&fields,word);
    unsigned style=word>>13;
    fc_terrain_texture(&fields,packet,sheet,uv,3+(map_xy && (style&1)));
    if (!map_xy && (style&1)) fc_set_u16(packet+14,fc_get_u16(uv+6));
    fc_terrain_bind(&fields,packet,sheet,fc_terrain_style(word,style,style));
    switch (style) {
    case FC_TERRAIN_FLAT:case FC_TERRAIN_FLAT+1:
        fc_set_u8(fc_draw_colour(packet,0),word&~3u);
        break;
    case FC_TERRAIN_INDEXED:case FC_TERRAIN_INDEXED+1: {
        uint32_t levels=(word<<16)|fc_get_u16(face.material+2);
        fc_terrain_levels(&fields,packet,levels);
        if (style&1) fc_set_u8(fc_draw_colour(packet,3),levels<<2);
        break;
    }
    case FC_TERRAIN_RGB:case FC_TERRAIN_RGB+1: {
        uint32_t palette=fc_get_u32(section);
        color(packet,0,palette,word&255);
        uint32_t pair=fc_get_u16(face.material+2);
        color(packet,1,palette,pair>>8);
        color(packet,2,palette,pair&255);
        if (style&1) color(packet,3,palette,fc_get_u16(face.material+4)>>8);
        break;
    }
    case FC_TERRAIN_LIGHT_TRIANGLE:
        triangle(packet,tile,word&7);
        break;
    case FC_TERRAIN_LIGHT_QUAD: {
        FcTerrainCell cell=fc_terrain_cell(tile);
        fc_terrain_top(&fields,packet,tile,cell);
        fc_terrain_bottom(&fields,packet,cell);
        break;
    }
    }
}

void fc_tactical_material(uint32_t packet,uint32_t section,uint32_t command,uint32_t tile,
                          const uint16_t xy[8]) {
    material(packet,section,command,tile,xy);
}

static uint32_t depth(uint32_t point) {
    return (uint32_t)(int16_t)fc_get_u16(point+PC_POINT_Z);
}

static void draw_face(uint32_t base,uint32_t command,uint32_t section,uint32_t tile) {
    if (!fc_wide_packet_room()) return;
    uint32_t shape=FC_TERRAIN_SHAPES+4*((command>>15)&127);
    uint32_t point[4],any=0,common=255;
    for (unsigned i=0;i<4;i++) {
        point[i]=base+PC_POINT_BYTES*fc_get_u8(shape+i);
        unsigned mask=fc_get_u8(point[i]+PC_POINT_MASK);
        any|=mask;
        common&=mask;
    }
    if ((any&1) || (!(any&2) && common)) return;
    uint32_t a=point[0],b=point[1],c=point[2],d=point[3];
    if ((command&1) && fc_model_cross(fc_get_u32(a),fc_get_u32(b),fc_get_u32(c)).backface) return;
    /* Triangles repeat the first corner in the fourth slot. */
    uint32_t z=a==d?fc_model_triangle_depth(depth(a),depth(b),depth(c))
                   :fc_model_quad_depth(depth(a),depth(b),depth(c),depth(d));
    uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
    fc_shadow_face(packet,a,b,c,d);
    fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    fc_set_u32(packet,z);
    for (unsigned i=0;i<4;i++) fc_set_u32(fc_draw_x(packet,i),fc_get_u32(point[i]));
    fc_set_u8(packet+FC_DRAW_BLEND,1);
    material(packet,section,command,tile,NULL);
}

static void tile_group(uint32_t section,uint32_t points,uint32_t z,uint32_t x,uint32_t tile) {
    uint32_t offset=fc_get_u16(section+TILE_OFFSETS+2*tile)>>4;
    uint32_t stream=section+TILE_STREAM+offset,side=tile;
    for (unsigned visited=0;visited<16;stream+=4) {
        uint32_t command=fc_get_u32(stream),current=tile;
        unsigned direction=fc_get_u8(FACE_DIRECTIONS+((command>>15)&127))&7;
        /* The low bit closes the current tile. The same tile may have
           several faces, each with its own direction and material. */
        if (command&1) {
            command&=~1u;
            tile++;
            if (!(++visited&3)) tile+=12;
        }
        switch (direction) {
        case 0:command|=(command>>11)&1;break;
        case 1:side=(current&240)-x;break;
        case 2:side=((current&15)<<4)-z;break;
        case 3:side=(current&240)+(((current&15)+1)<<4)-z-x;break;
        case 4:side=(current&240)-((current&15)<<4)-x+z;break;
        }
        if (direction && !fc_view_face_visible(command,(int32_t)side)) continue;
        draw_face(points+CORNER_BYTES*(current+(current>>4)),command,section,current);
    }
}

void fc_draw_terrain(uint32_t z,uint32_t x,uint32_t table,const uint32_t basis[9]) {
    fc_shadow_begin(z,x,table);
    uint32_t points=fc_get_u32(PC_TERRAIN_POINTS),camera=fc_get_u32(PC_VIEW);
    uint32_t camera_z=fc_shift_signed(fc_get_u32(camera+8),9)-(z<<8);
    uint32_t camera_x=fc_shift_signed(fc_get_u32(camera),9)-(x<<8);
    fc_set_u8(PC_LIGHT_GRID_CURRENT,255);
    for (unsigned row=0;row<FC_VIEW_TILES;row++) {
        for (unsigned col=0;col<FC_VIEW_TILES;col++) {
            uint32_t entry=table+pc_view_tile_offset(row,col),mask=fc_get_u32(entry);
            if (!mask) continue;
            uint32_t section=fc_get_u32(entry+4);
            fc_terrain_section_effects(section);
            corners(section,points,entry+8,mask,basis);
            /* The least significant mask bit belongs to the far corner. */
            for (unsigned i=0;i<16;i++,mask>>=1) {
                if (!(mask&1)) continue;
                unsigned tile=4*(3-(i&3))+64*(3-(i>>2));
                tile_group(section,points,camera_z-256*col,camera_x-256*row,tile);
            }
        }
    }
}
