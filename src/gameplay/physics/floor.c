/* Floor sampling for terrain columns and moving supports. Coordinates
   and heights retain the signed, wrapping fixed-point arithmetic of maps. */
#include "floor.h"
#include "terrain_column.h"
#include "gameplay/actors/rewrite_moving_platform_layout.h"
#include "math/native_geometry.h"
#include "math/normal_table.h"
#include "platform/records.h"

static int tile_height(FcFloorTile tile,unsigned shape,uint32_t *height) {
    uint32_t a=fc_terrain_corner(tile,shape,0),b=fc_terrain_corner(tile,shape,1),c=fc_terrain_corner(tile,shape,2);
    FcSurfaceEdges edges;
    if (shape<=FC_COLUMN_LAST_TRIANGLE) {
        unsigned plane=fc_get_u8(PC_TERRAIN_FACE_CLASSES+shape)>>3;
        if (!fc_triangle_edges(plane,a,b,c,tile.u,tile.v,&edges)) return 0;
    } else {
        edges.left=fc_surface_edge(a,b,tile.u);
        edges.right=fc_surface_edge(fc_terrain_corner(tile,shape,3),c,tile.u);
    }
    *height=2*edges.left+fc_shift_signed(fc_height_delta(edges,tile.v),15);
    return 1;
}

uint32_t fc_ranked_floor(const volatile uint32_t point[3],int32_t rank) {
    FcTerrainColumn column;
    if (rank< -2 || rank>2 || !fc_terrain_column(point[0],point[2],&column)) return 0;
    uint32_t heights[FC_COLUMN_MAX_FACES];
    unsigned count=0;
    for (unsigned i=0;i<column.count;i++) {
        unsigned shape=(fc_get_u32(column.first+4*i)>>15)&127;
        if (shape>FC_COLUMN_LAST_SURFACE) break;
        uint32_t y;
        if (!tile_height(column.tile,shape,&y)) continue;
        unsigned j=count++;
        while (j && (int32_t)heights[j-1]>(int32_t)y) {
            heights[j]=heights[j-1];
            j--;
        }
        heights[j]=y;
    }
    if (!count) return 0;
    unsigned index=rank==-2 ? 0 : rank==-1 ? count-1 : (unsigned)rank;
    /* Custom maps may request a layer above the available surfaces.
       Treat it like an empty column, independent of previous queries. */
    return index<count ? heights[index] : 0;
}

void fc_local_point(const volatile uint32_t pose[12],const volatile uint32_t point[3],
                    volatile uint32_t out[3]) {
    fc_transform_point(pose,point,out);
    for (unsigned i=0;i<3;i++) out[i]+=pose[9+i];
}

static uint32_t signed_half(uint32_t offset) {
    return (uint32_t)(int16_t)fc_get_u16(offset);
}

/* Boxes are ordered. Multi-box bounds start with a broad envelope,
   followed by the individual boxes. The first hit wins. */
static int platform_box(uint32_t actor,const uint32_t point[3],uint32_t *height) {
    uint32_t distance=fc_ground_distance(fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER),point);
    uint32_t limit=signed_half(actor+PC_PLATFORM_DISTANCE_LIMIT)<<4;
    if ((int32_t)distance>=(int32_t)limit) return 0;
    uint32_t inverse[12],local[3];
    const uint32_t *pose=fc_game_pointer(actor+PC_ACTOR_BASIS);
    fc_invert_pose(pose,inverse);
    fc_local_point(inverse,point,local);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t frame=signed_half(actor+PC_PLATFORM_FRAME);
    uint32_t bounds=fc_get_u32(model+PC_PLATFORM_MODEL_BOUNDS);
    uint32_t count=fc_get_u32(bounds),stride=fc_get_u32(bounds+4);
    uint32_t box=bounds+PC_PLATFORM_BOUNDS_DATA+(frame<<4);
    if ((int32_t)count>1) {
        box+=stride;
        --count;
    }
    do {
        if (fc_inside_support_extent(local[0],signed_half(box),signed_half(box+6)) &&
            fc_inside_support_extent(local[2],signed_half(box+4),signed_half(box+10))) {
            uint32_t y=signed_half(box+2),radius=signed_half(box+8);
            if ((int32_t)(local[1]+512)>=(int32_t)((y-radius)<<4)) {
                local[1]=(y+radius)<<4;
                uint32_t world[3];
                fc_local_point(pose,local,world);
                *height=(world[1]+128)&~255u;
                return 1;
            }
        }
        box+=stride;
    } while ((int32_t)--count>0);
    return 0;
}

static int platform_top(const uint32_t point[3],volatile uint32_t normal[3],
                        volatile uint32_t *material,volatile uint32_t *support,
                        uint32_t *height) {
    uint32_t count=fc_get_u32(PC_PLATFORM_SUPPORT_COUNT);
    for (unsigned i=0;(int32_t)i<(int32_t)count;i++) {
        uint32_t entry=PC_PLATFORM_SUPPORT_LIST+i*PC_PLATFORM_SUPPORT_BYTES;
        uint32_t actor=fc_get_u32(entry);
        if (!(fc_get_u32(actor+PC_ACTOR_FLAGS)&0x20000000)) continue;
        uint32_t top;
        if (!platform_box(actor,point,&top)) continue;
        if ((int32_t)top<(int32_t)*height) break;
        if (normal)
            for (unsigned j=0;j<3;j++) normal[j]=fc_get_u32(actor+PC_PLATFORM_SECOND+4*j);
        *support=actor;
        if (material) *material=fc_get_u8(entry+PC_PLATFORM_SUPPORT_MATERIAL);
        *height=top;
        return 1;
    }
    *support=0;
    return 0;
}

static void floor_normal(FcFloorTile tile,unsigned shape,volatile uint32_t normal[3]) {
    uint32_t y=fc_terrain_corner(tile,shape,0);
    uint32_t a=fc_terrain_corner(tile,shape,1)-y,b=fc_terrain_corner(tile,shape,2)-y;
    unsigned plane;
    if (shape<=FC_COLUMN_LAST_TRIANGLE) plane=fc_get_u8(PC_TERRAIN_FACE_CLASSES+shape)>>3;
    else if (tile.u>tile.v) plane=3;
    else {
        a=b;
        b=fc_terrain_corner(tile,shape,3)-y;
        plane=2;
    }
    /* The four triangle orientations use one or two slopes scaled by
       32. The second orientation reverses the first slope for X only. */
    unsigned first=plane==1 || plane==3 ? 5 : 0;
    unsigned second=plane==1 ? 0 : 5;
    unsigned third=plane==1 || plane==2 ? 5 : 0;
    uint32_t z=(b<<third)-(a<<5);
    uint32_t base=1u<<(second+5),other=1u<<(first+third);
    uint32_t up=plane==1 ? base+other : base-other;
    if (plane==1) a=0u-a;
    FcVector vector={(a<<first)-(b<<second),up,z};
    fc_normalize(&vector,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
    normal[0]=vector.x;
    normal[1]=vector.y;
    normal[2]=vector.z;
}

uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    if (material) *material=0;
    uint32_t position[3]={point[0],point[1],point[2]};
    FcTerrainColumn column;
    if (!fc_terrain_column(position[0],position[2],&column)) return 0;
    /* Prefer the highest surface strictly below the tolerance limit.
       If every surface is above that limit, use the lowest one. */
    uint32_t limit=position[1]+512;
    uint32_t lowest=0x40000000,chosen=0xc0000000;
    uint32_t low_face=0,face=0;
    for (unsigned i=0;i<column.count;i++) {
        uint32_t entry=fc_get_u32(column.first+4*i);
        unsigned shape=(entry>>15)&127,channel=(entry>>13)&3;
        if (shape>FC_COLUMN_LAST_SURFACE) break;
        if (channel && (fc_get_u8(column.block+FC_COLUMN_MATERIALS+channel)&0x40)) continue;
        uint32_t y;
        if (!tile_height(column.tile,shape,&y)) continue;
        if ((int32_t)y<(int32_t)lowest) {
            lowest=y;
            low_face=entry;
        }
        if ((int32_t)y<(int32_t)limit && (int32_t)y>(int32_t)chosen) {
            chosen=y;
            face=entry;
        }
    }
    if (lowest==0x40000000) return 0;
    if (chosen==0xc0000000) {
        chosen=lowest;
        face=low_face;
    }
    if (support && platform_top(position,normal,material,support,&chosen)) return chosen;
    if (material && (int32_t)(limit-chosen)<8192)
        *material=fc_get_u8(column.block+FC_COLUMN_MATERIALS+((face>>13)&3));
    if (normal) floor_normal(column.tile,(face>>15)&127,normal);
    return chosen;
}
