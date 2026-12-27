/* Trace the portion between adjacent grid crossings through one cell.
   Heights and wall spans come from the same column as floor sampling. */
#include "terrain_ray.h"
#include <string.h>
#include "terrain_column.h"
#include "math/native_integer.h"
#include "math/native_vector.h"

typedef struct {
    FcZxy point;
    uint32_t top,surface;
} RayHit;

enum { CELL=8192, CELL_STEP=CELL<<5, NO_CROSSING=1<<30 };

static uint32_t surface(uint32_t block,uint32_t face,uint32_t kind) {
    unsigned channel=(face>>13)&3;
    return kind|((uint32_t)fc_get_u8(block+FC_COLUMN_MATERIALS+channel)<<8);
}

static int across_floor(FcTerrainColumn column,unsigned mesh,unsigned cut,
                       FcZxy start,FcZxy end) {
    uint32_t a=fc_terrain_corner(column.tile,mesh,0);
    uint32_t b=fc_terrain_corner(column.tile,mesh,1);
    uint32_t c=fc_terrain_corner(column.tile,mesh,2);
    int32_t high=(int32_t)start.y>>8,low=(int32_t)end.y>>8;
    if (high<low) { int32_t swap=high; high=low; low=swap; }
    if (high<(int32_t)a && high<(int32_t)b && high<(int32_t)c) return 0;
    if (low>(int32_t)a && low>(int32_t)b && low>(int32_t)c) return 0;
    switch (cut) {
    case 0: return fc_across_plane(start,end,fc_plane_basis(a,b,c,32,0,0),0,a);
    case 1: return fc_across_plane(start,end,fc_plane_basis(a,b,c,0,32,0u-32),32,b);
    case 2: return fc_across_plane(start,end,fc_plane_basis(a,b,c,32,32,0),0,a);
    case 3: case 4: return fc_across_plane(start,end,fc_plane_basis(a,b,c,32,0,32),0,a);
    default: return 0;
    }
}

enum WallKind { CROSS_X=1,CROSS_Z,CROSS_SUM,CROSS_DIFFERENCE };
enum Crossing { MISS, TOUCHED, PARALLEL };

static enum Crossing crossing(FcZxy start,FcZxy end,unsigned kind,
                               FcWallSelection *selection,FcZxy *out) {
    if (kind==CROSS_X) {
        if ((int32_t)start.x>0 && (int32_t)end.x>0) return MISS;
        *out=!start.x?start:end;
        return TOUCHED;
    }
    if (kind==CROSS_Z) {
        if ((int32_t)start.z>0 && (int32_t)end.z>0) return MISS;
        *out=!start.z?start:end;
        return TOUCHED;
    }
    if (kind!=CROSS_SUM && kind!=CROSS_DIFFERENCE) return MISS;
    uint32_t first=kind==CROSS_SUM?start.z+start.x-CELL:start.z-start.x;
    uint32_t last=kind==CROSS_SUM?end.z+end.x-CELL:end.z-end.x;
    fc_wall_diagonal(selection,last);
    if (last && (int32_t)(first^last)>=0) return MISS;
    uint32_t dz=end.z-start.z,dx=end.x-start.x;
    if (!dz) { *out=start; return TOUCHED; }
    uint32_t divisor=kind==CROSS_SUM?dx+dz:dx-dz;
    if (!divisor) return PARALLEL;
    uint32_t z=fc_ray_divide(dx*start.z+(kind==CROSS_SUM?CELL-start.x:0u-start.x)*dz,divisor);
    out->z=z;
    out->x=kind==CROSS_SUM?CELL-z:z;
    out->y=start.y+fc_ray_divide((z-start.z)*(end.y-start.y),dz);
    return TOUCHED;
}

static FcWallSpan wall_limits(FcFloorTile tile,unsigned mesh,unsigned kind,
                              unsigned band,FcZxy point) {
    uint32_t a=fc_terrain_corner(tile,mesh,0);
    uint32_t b=fc_terrain_corner(tile,mesh,1);
    uint32_t c=fc_terrain_corner(tile,mesh,2);
    uint32_t d=fc_terrain_corner(tile,mesh,3);
    /* Triangular ends share a corner. The two diagonal directions
       put that corner on opposite edges. */
    static const unsigned upper[]={0,12,10,6,8};
    if (band==upper[kind]) {
        d=c; c=b; b=a;
    } else if (band+1==upper[kind]) {
        if (kind==CROSS_SUM) { d=b; b=c; c=d; }
        else d=c;
    }
    return fc_wall_limits(a,b,c,d,kind==CROSS_Z?point.x:point.z);
}

static RayHit cell_hit(FcWallSelection *selection,FcZxy first,FcZxy last,int floors) {
    uint32_t x=fc_ray_midpoint(first.x,last.x),z=fc_ray_midpoint(first.z,last.z);
    FcTerrainColumn column;
    if (!fc_terrain_column(x,z,&column)) return (RayHit){0};
    uint32_t base_x=x&~(CELL-1u),base_z=z&~(CELL-1u);
    FcZxy start={first.z-base_z,first.x-base_x,first.y};
    FcZxy end={last.z-base_z,last.x-base_x,last.y};
    RayHit walls[FC_COLUMN_MAX_FACES];
    unsigned count=0;
    for (unsigned i=0;i<column.count;i++) {
        uint32_t face=fc_get_u32(column.first+4*i);
        unsigned mesh=(face>>15)&127;
        unsigned shape=fc_get_u8(PC_TERRAIN_FACE_CLASSES+mesh);
        if (mesh<=FC_COLUMN_LAST_SURFACE) {
            if (floors && across_floor(column,mesh,shape>>3,start,end)) {
                /* The higher endpoint is reported, including the last
                   endpoint on ties at the map's height precision. */
                FcZxy point=((int32_t)last.y>>8)<((int32_t)first.y>>8)?first:last;
                return (RayHit){point,point.y,surface(column.block,face,5)};
            }
            continue;
        }
        unsigned kind=shape&7;
        FcZxy point;
        enum Crossing side=crossing(start,end,kind,selection,&point);
        if (side==PARALLEL) return (RayHit){0};
        if (side==MISS) continue;
        FcWallSpan span=wall_limits(column.tile,mesh,kind,shape>>3,point);
        if ((int32_t)point.y<=(int32_t)span.low || (int32_t)point.y>=(int32_t)span.high) continue;
        walls[count++]=(RayHit){point,span.high,surface(column.block,face,kind)};
    }
    if (!count) return (RayHit){0};
    unsigned best=count-1;
    if (count>1) {
        /* Later walls win a tie. A diagonal can change the cutoff even
           if its own vertical span missed the segment. */
        while (count) {
            const FcZxy point=walls[--count].point;
            FcRayRange range=fc_ray_distance(point.z-start.z,point.x-start.x);
            if (fc_wall_nearer(selection,range.metric)) best=count;
        }
    }
    walls[best].point.x+=base_x;
    walls[best].point.z+=base_z;
    return walls[best];
}

/* Walk two sorted sets of intersections, one per axis, in fixed point.
   Keep the original rounding order. Stepping from a rounded tile
   coordinate instead changes the result of long grazing shots. */
typedef struct {
    uint32_t major,minor,y;
    uint32_t major_step,minor_step,rise;
} Boundary;

static Boundary major_crossings(FcRayAxes axes,uint32_t y,uint32_t dy) {
    if ((axes.first_major>>18)==(axes.end_major>>18))
        return (Boundary){.major=NO_CROSSING};
    uint32_t major=(axes.first_major&~(CELL_STEP-1u))+CELL_STEP;
    uint32_t distance=major-axes.first_major;
    uint32_t slope=fc_ray_slope(axes.minor,axes.major);
    uint32_t rise=fc_ray_slope(dy,axes.major);
    return (Boundary){major,axes.first_minor+fc_ray_offset(slope,distance),
        y+fc_ray_offset(rise,distance),CELL_STEP,fc_shift_signed(slope,3),fc_shift_signed(rise,3)};
}

static Boundary minor_crossings(FcRayAxes axes,uint32_t y,uint32_t dy) {
    uint32_t crossings=fc_shift_signed(axes.end_minor,18)-fc_shift_signed(axes.first_minor,18);
    if (!crossings) return (Boundary){.major=NO_CROSSING};
    int reverse=crossings>>31;
    uint32_t minor=(axes.first_minor&~(CELL_STEP-1u))+(reverse?0:CELL_STEP);
    uint32_t step=reverse?0u-CELL_STEP:CELL_STEP;
    uint32_t distance=minor-axes.first_minor;
    if (crossings==1 || crossings==UINT32_MAX) {
        uint32_t fraction=fc_ray_fraction(distance,axes.minor);
        return (Boundary){axes.first_major+fc_fixed_product(fraction,axes.major),minor,
            y+fc_fixed_product(fraction,dy),NO_CROSSING>>3,step,fc_shift_signed(dy,3)};
    }
    uint32_t span=reverse?0u-axes.minor:axes.minor;
    uint32_t slope=fc_ray_slope(axes.major,span),rise=fc_ray_slope(dy,span);
    uint32_t offset=fc_ray_offset(slope,distance),height=fc_ray_offset(rise,distance);
    return (Boundary){axes.first_major+(reverse?0u-offset:offset),minor,
        y+(reverse?0u-height:height),fc_shift_signed(slope,3),step,fc_shift_signed(rise,3)};
}

static FcZxy world_point(uint32_t major,uint32_t minor,uint32_t y,unsigned flags) {
    uint32_t a=fc_shift_signed(major+16,5),b=fc_shift_signed(minor+16,5);
    if (flags&2) {
        a=0u-a;
        b=0u-b;
    }
    return (FcZxy){flags&1?b:a,flags&1?a:b,fc_shift_signed(y+16,5)};
}

static int within_axis(uint32_t first,uint32_t last,uint32_t extent) {
    int32_t limit=(int32_t)((extent-1)<<22);
    return (int32_t)first>=0 && (int32_t)first<limit && (int32_t)last>=0 && (int32_t)last<limit;
}

static uint32_t cast(FcWallSelection *walls,const void *start,const void *end,
                     void *hit,void *height,int floors) {
    uint32_t from[3],to[3];
    memcpy(from,start,sizeof from);
    memcpy(to,end,sizeof to);
    uint32_t grid=fc_get_u32(PC_TERRAIN_GRID);
    uint32_t z0=from[2]<<5,z1=to[2]<<5,x0=from[0]<<5,x1=to[0]<<5;
    if (!within_axis(z0,z1,fc_get_u32(grid+PC_TERRAIN_WIDTH)) ||
        !within_axis(x0,x1,fc_get_u32(grid+PC_TERRAIN_HEIGHT))) return 0;
    FcRayAxes axes=fc_ray_axes(z0,x0,z1,x1);
    uint32_t y0=from[1]<<5,y1=to[1]<<5;
    Boundary major=major_crossings(axes,y0,y1-y0),minor=minor_crossings(axes,y0,y1-y0);
    FcZxy first=world_point(axes.first_major,axes.first_minor,y0,axes.flags);
    for (;;) {
        /* Major first on exact corners. Test the final partial cell once. */
        Boundary *next=(int32_t)major.major<=(int32_t)minor.major?&major:&minor;
        int final=(int32_t)next->major>=(int32_t)axes.end_major;
        FcZxy last=final?world_point(axes.end_major,axes.end_minor,y1,axes.flags)
                        :world_point(next->major,next->minor,next->y,axes.flags);
        RayHit result=cell_hit(walls,first,last,floors);
        if (result.surface) {
            if (height) memcpy(height,&result.top,sizeof result.top);
            if (hit) {
                uint32_t point[]={result.point.x,result.point.y,result.point.z};
                memcpy(hit,point,sizeof point);
            }
            return result.surface;
        }
        if (final) return 0;
        first=last;
        next->major+=next->major_step;
        next->minor+=next->minor_step;
        next->y+=next->rise;
    }
}

uint32_t fc_cast_ray(const void *start,const void *end,void *hit,void *height,uint32_t mode) {
    FcWallSelection walls=fc_begin_footprint();
    return cast(&walls,start,end,hit,height,mode!=0);
}

uint32_t fc_cast_player_beam(const uint32_t origin[3],const uint32_t aim[3],uint32_t hit[3]) {
    /* A beam can enter and leave through different walls of one tile.
       Start with the full distance range so the entry hit wins in
       either face order. Diagonals still supply their own cutoff. */
    FcWallSelection walls={.limit=INT32_MAX};
    return cast(&walls,origin,aim,hit,NULL,1);
}

uint32_t fc_cast_footprint(FcWallSelection *walls,const void *start,const void *end,void *hit) {
    return cast(walls,start,end,hit,NULL,0);
}
