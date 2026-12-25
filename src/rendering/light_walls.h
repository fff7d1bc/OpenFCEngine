#ifndef FC_LIGHT_WALLS_H
#define FC_LIGHT_WALLS_H

/* Restrict the optional cover test to visible wall tiles with known
   geometry and completely opaque art. Never close a glass panel,
   window, grate, passage or a gap beside a sloped face by inference. */
#include "scene_data.h"
#include "opengl/local_lights.h"
#include <string.h>

struct light_walls {
    hd_light_walls data;
    float weights[HD_WALL_LIMIT];
    unsigned count;
};
_Static_assert(FC_LIGHT_LIMIT==12 && HD_WALL_LIMIT==20 && FC_TILE_UNITS==8192,
               "Keep the light cover uniforms and fragment tests in sync");

/* Two distinct columns, each with the same two endpoints. Check all
   four corners, not just extents, so a triangle or trapezoid cannot
   claim the missing half. Terrain coordinates begin at map origin. */
static int light_wall_panel(const struct fc_terrain_corner *p,float out[4]){
    int fixed_x=p[0].x==p[1].x && p[0].x==p[2].x && p[0].x==p[3].x;
    int plane=fixed_x?p->x:p->z,start=fixed_x?p->z:p->x;
    int low=p->y,high=low;
    if(plane<0)return 0;
    for(unsigned i=0;i<4;i++){
        if(p[i].depth<=0 || (!fixed_x && p[i].z!=plane))return 0;
        int along=fixed_x?p[i].z:p[i].x;
        if(along<start)start=along;
        if(p[i].y<low)low=p[i].y;
        if(p[i].y>high)high=p[i].y;
    }
    if(start<0 || low==high)return 0;
    unsigned seen=0;
    for(unsigned i=0;i<4;i++){
        unsigned delta=(unsigned)(fixed_x?p[i].z:p[i].x)-(unsigned)start;
        if(delta && delta!=FC_TILE_UNITS)return 0;
        if(p[i].y!=low && p[i].y!=high)return 0;
        seen|=1u<<((delta?2:0)+(p[i].y==high));
    }
    if(seen!=15)return 0;
    out[0]=(plane+1.f)*(fixed_x?1.f:-1.f);
    out[1]=start;out[2]=low;out[3]=high;
    return 1;
}

static void light_wall_add(struct light_walls *list,const float (*lamps)[8],unsigned count,
                           const struct fc_terrain_corner *p,const uint8_t bounds[4],
                           const uint8_t *indices){
    float rect[4];
    if(!light_wall_panel(p,rect))return;
    unsigned hits=0;
    float weight=0;
    for(unsigned j=0;j<count;j++){
        const float *lamp=lamps[j];
        float x=lamp[rect[0]>0?0:2]-(fabsf(rect[0])-1.f);
        float z=lamp[rect[0]>0?2:0]-rect[1];
        z=z<0?z:z>FC_TILE_UNITS?z-FC_TILE_UNITS:0;
        float y=lamp[1]<rect[2]?lamp[1]-rect[2]:lamp[1]>rect[3]?lamp[1]-rect[3]:0;
        float falloff=1.f-(x*x+y*y+z*z)*lamp[3];
        if(falloff<=0 || fabsf(x)<32.f)continue;
        hits|=1u<<j;
        weight+=falloff*falloff*(lamp[4]+lamp[5]+lamp[6]);
    }
    if(!hits)return;
    /* A single index-zero texel inside the face's UV rectangle is
       enough for us to leave the light alone. */
    for(unsigned y=bounds[1];y<=bounds[3];y++)
        if(memchr(indices+256*y+bounds[0],0,bounds[2]+1u-bounds[0]))return;
    unsigned slot=list->count;
    if(slot==HD_WALL_LIMIT){
        /* Bound work on dense scenes by the energy at the nearest
           reachable point on each panel. Do not evict a light. */
        slot=0;
        for(unsigned i=1;i<HD_WALL_LIMIT;i++)
            if(list->weights[i]<list->weights[slot])slot=i;
        if(list->weights[slot]>=weight)return;
    }else list->count++;
    list->weights[slot]=weight;
    memcpy(list->data.panels[slot],rect,sizeof rect);
    for(unsigned j=0;j<count;j++){
        float *mask=&list->data.masks[j/4][j%4];
        unsigned bit=1u<<slot;
        *mask=(float)((hits&(1u<<j))?((unsigned)*mask|bit):((unsigned)*mask&~bit));
    }
}
#endif
