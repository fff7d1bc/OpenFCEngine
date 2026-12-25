#ifndef FC_FIRE_EDGES_H
#define FC_FIRE_EDGES_H
#include "scene_data.h"
#include "opengl/local_lights.h"
#include "rewrite_draw_layout.h"
#include <math.h>
#include <string.h>

/* Only a nearby edge can soften a flame. A wall in the foreground
   obscuring a distant fire keeps its original silhouette. */
static float fire_distance(const struct fc_fire_sprite *s,const struct fc_terrain_corner *a,
                           const struct fc_terrain_corner *b){
 float x=(float)s->x-a->x,y=(float)s->y-a->y,z=(float)s->z-a->z;
 float dx=(float)b->x-a->x,dy=(float)b->y-a->y,dz=(float)b->z-a->z;
 float n=dx*dx+dy*dy+dz*dz;
 if(!n)return 0;
 float t=fmaxf(0,fminf(1,(x*dx+y*dy+z*dz)/n));
 x-=t*dx;y-=t*dy;z-=t*dz;
 return fminf(1,2-sqrtf(x*x+y*y+z*z)/s->radius);
}

/* Each half-plane is positive outside the tile. The fragment program
   takes their maximum so a corner rounds off on both sides. */
struct fire_plane {float x,y,z;};
static float fire_side(struct fire_plane e,const hd_vertex *v){
 return e.x*v->x+e.y*v->y+e.z;
}
static float fire_edge(const struct fc_fire_sprite *s,const hd_vertex *sprite,
                       const struct fc_terrain_polygon *face,const hd_vertex *tile,
                       const hd_texture *page,hd_vertex *const *tip,struct fire_plane plane[3]){
 static const unsigned index[]={0,1,2,5};
 float strength=0;
 int winding=0;
 unsigned edges=0,overlap=0xff;
 if(face->count!=4)return 0;
 /* A terrain quad spans at most one tile in X and Z. */
 float limit=FC_TILE_UNITS+2.f*s->radius;
 if(fabsf((float)s->x-face->p[0].x)>limit || fabsf((float)s->z-face->p[0].z)>limit)return 0;
 for(unsigned i=0;i<4;i++){
  unsigned j=(i+1)%4;
  const hd_vertex *a=tile+index[i],*b=tile+index[j],*c=tile+index[(i+2)%4];
  float x=b->x-a->x,y=b->y-a->y,turn=x*(c->y-b->y)-y*(c->x-b->x);
  if(!turn || (winding && (turn<0?-1:1)!=winding))return 0;
  winding=turn<0?-1:1;
  int outside=0,inside=0;
  for(unsigned k=0;k<4;k++){
   const hd_vertex *v=sprite+index[k];
   float d=winding*(y*(v->x-a->x)-x*(v->y-a->y));
   if(d<0)inside=1;
   if(d>0)outside=1;
  }
  if(!inside)return 0;
  /* A tip behind an earlier tile is evidence only when that tile
     actually crosses the tip. Require corners on both sides. */
  if(tip)for(unsigned k=0;k<8;k++){
   const hd_vertex *v=tip[k/4]+index[k%4];
   if(winding*(y*(v->x-a->x)-x*(v->y-a->y))>=0)overlap&=~(1u<<k);
  }
  if(!outside)continue;
  if(edges==3)return 0;
  float inverse=winding/sqrtf(x*x+y*y);
  plane[edges++]=(struct fire_plane){y*inverse,-x*inverse,(x*a->y-y*a->x)*inverse};
  strength=fmaxf(strength,fire_distance(s,face->p+i,face->p+j));
 }
 if(!edges || !strength || (tip && (!overlap || overlap==0xff)))return 0;
 /* The sprite is a projected rectangle. Check its two axes too. */
 for(unsigned i=1;i<=5;i+=4){
  float x=sprite[i].x-sprite->x,y=sprite[i].y-sprite->y;
  int inside=0,outside=0;
  for(unsigned k=0;k<4;k++){
   const hd_vertex *v=tile+index[k];
   float d=x*(v->x-sprite->x)+y*(v->y-sprite->y);
   if(d>0)inside=1;
   if(d<x*x+y*y)outside=1;
  }
  if(!inside || !outside)return 0;
 }
 /* Never darken a sprite through the holes of a grate or a fence. */
 const uint8_t *rect=tile->bounds;
 for(unsigned y=rect[1];y<=rect[3];y++)
  if(memchr(page->indices+256*y+rect[0],0,1+rect[2]-rect[0]))return 0;
 while(edges<3)plane[edges++]=(struct fire_plane){0,0,-1};
 return strength;
}

/* The split yellow core and the first visible leaf can sort to opposite
   sides of a ramp. Use one projected contour across the three draws.
   Neither a hidden pixel nor a draw packet is restored or moved. */
static void fade_fire(const hd_frame *f,const hd_camera *c,hd_vertex *vertices){
 const struct fc_fire_pass *pass=f->fire;
 const struct fc_terrain_pass *terrain=f->terrain;
 if(pass->count>FC_FIRE_LIMIT || !terrain->faces)return;
 for(unsigned n=0;n<pass->count;n++){
  const struct fc_fire_sprite *s=pass->sprites+n;
  if(!s->packet || s->radius<=0)continue;
  hd_vertex *part[3]={0};
  unsigned at[3]={0};
  for(unsigned i=0;i<c->draw_count;i++){
   const hd_draw *d=hd_camera_draw(c,i);
   if(d->blend!=HD_ADD || !d->glow_packet || d->count!=6)continue;
   unsigned k;
   if(d->shade==HD_FLAT_ADD_SUB && d->glow_packet==s->packet)k=0;
   else if(s->tip && d->shade==HD_SOLID && d->glow_packet==s->tip)k=1;
   else if(s->tip && d->shade==HD_SOLID && d->glow_packet==s->tip+FC_DRAW_PACKET_BYTES)k=2;
   else continue;
   hd_vertex *v=vertices+d->first;
   if(v->shadow.surface[3] || v->shadow.ids[0])continue;
   part[k]=v;
   at[k]=i;
  }
  hd_vertex *v=part[0];
  if(!v)continue;
  float width=fminf(hypotf(v[1].x-v[0].x,v[1].y-v[0].y),hypotf(v[5].x-v[0].x,v[5].y-v[0].y));
  float band=fminf(width*0.14f,hd_view_scale(&c->presentation)*38.4f);
  if(band<1)continue;
  unsigned parts=part[1] && part[2]?3:1;
  unsigned first=at[0];
  if(parts==3 && at[1]<first && at[2]<first)first=at[1]>at[2]?at[1]:at[2];
  float best=0;
  /* The closest possible intersection has strength one. */
  for(unsigned j=first+1;j<c->draw_count && best<1;j++){
   const hd_draw *r=hd_camera_draw(c,j);
   if(r->blend!=HD_OPAQUE || !r->world_texture || r->count!=6 || r->glow_packet<terrain->base)continue;
   unsigned off=r->glow_packet-terrain->base;
   if(off%FC_DRAW_PACKET_BYTES || off/FC_DRAW_PACKET_BYTES>=terrain->count)continue;
   const struct fc_terrain_polygon *face=terrain->faces+off/FC_DRAW_PACKET_BYTES;
   struct fire_plane edge[3];
   float amount=fire_edge(s,v,face,vertices+r->first,c->textures+r->tex,j<at[0]?part+1:NULL,edge);
   if(amount<=best)continue;
   best=amount;
   for(unsigned p=0;p<parts;p++)for(unsigned k=0;k<6;k++){
    float *out=part[p][k].shadow.surface;
    for(unsigned a=0;a<3;a++)out[a]=fire_side(edge[a],part[p]+k)/band;
    out[3]=-2-amount;
   }
  }
 }
}

#endif
