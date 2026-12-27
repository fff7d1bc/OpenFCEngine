/* Decode the PC's linked draw packets into geometry and material data.
   All reads from the game and its effect passes finish in this file. */
#include "scene_data.h"
#include "hud/rewrite_radio_layout.h"
#include "opengl/appearance.h"
#include "rewrite_draw_layout.h"
#include "opengl/local_lights.h"
#include "opengl/occlusion_order.h"
#include "opengl/glow_fade.h"
#include "impact_overlay.h"
#include "light_walls.h"
#include "fire_edges.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>

#define HD_MAX_NODES 8192u
#define HD_MAX_DRAWS 8192u
/* A triangle uses the first three corners. Every other admitted draw
   expands to one quad. Shadows and lights use the same vertices. */
static const unsigned triangle_corners[]={0,1,2,0,2,3};
enum { HD_QUAD_VERTICES=sizeof triangle_corners/sizeof *triangle_corners };
#define HD_MAX_VERTICES (HD_MAX_DRAWS*HD_QUAD_VERTICES)

/* Per-camera caches can outlive a submission. Only active pages join
   the compact texture list, in order of first use. A cache entry holds
   one exact source format and palette bank for its lifetime. */
struct cached_texture {
    uint32_t pixels,palette;
    unsigned rows,format,source_bytes;
    uint8_t *index;
    uint16_t *colors;
    uint64_t revision;
    unsigned seen,position;
};
struct original_sheet {
    uint16_t *source;
    uint64_t serial;
    int no_source;
};
struct camera_storage {
    hd_camera result;
    hd_presentation retained;
    hd_vertex *vertices;
    hd_draw *draws;
    hd_texture textures[HD_MAX_TEXTURES];
    unsigned vertex_count,draw_count,texture_count;
    uint16_t order[HD_MAX_DRAWS];
    float casters[FC_SHADOW_MAX][8];
    float lamps[FC_LIGHT_LIMIT][8],lamp_rise[FC_LIGHT_LIMIT],reach2[FC_LIGHT_LIMIT];
    unsigned lamp_count,lit_terrain,lit_units,wedges;
    struct light_walls walls;
    struct cached_texture cache[HD_MAX_TEXTURES];
    struct original_sheet art[FC_TEXTURE_SHEETS];
    unsigned cached_count,frame_id;
};

/* Links can cross arenas and need not be aligned. Keep full addresses,
   including empty and filtered links. One heap-backed table serves both
   cameras in turn. Only the occupied bits need clearing between lists. */
enum { VISIT_BITS=14, VISIT_SLOTS=1u<<VISIT_BITS };
_Static_assert(VISIT_SLOTS>=2*HD_MAX_NODES,"Keep the packet table at most half full");
struct packet_visits {
 uint32_t address[VISIT_SLOTS];
 uint32_t occupied[VISIT_SLOTS/32];
};
static int visit_packet(struct packet_visits *seen,uint32_t va){
 /* Take the high bits so ordinary packet strides spread across the table.
    An odd step visits every slot in a power-of-two table, so even colliding
    lists are guaranteed to find a free slot or the repeated address. */
 uint32_t hash=va*UINT32_C(0x9e3779b1);
 unsigned slot=hash>>(32-VISIT_BITS);
 for(;;){
  uint32_t *word=&seen->occupied[slot/32];
  uint32_t bit=UINT32_C(1)<<(slot%32);
  if(!(*word&bit)){
   *word|=bit;
   seen->address[slot]=va;
   return 1;
  }
  if(seen->address[slot]==va)return 0;
  slot=(slot+(hash|1u))&(VISIT_SLOTS-1);
 }
}

/* A matched pair owns separate geometry, pages and final draw order.
   Traversal and visibility scratch can be reused by the next camera. */
struct hd_scene {
    struct camera_storage main,*left;
    struct packet_visits visits;
    struct occlusion_draw surfaces[HD_MAX_DRAWS];
    int max_size;
    enum { EMPTY, LEFT_PENDING, SINGLE_COMPLETE, PAIR_COMPLETE } state;
};

static int allocate_view(struct camera_storage *v){
 v->vertices=malloc(HD_MAX_VERTICES*sizeof *v->vertices);
 v->draws=malloc(HD_MAX_DRAWS*sizeof *v->draws);
 if(v->vertices && v->draws)return 1;
 free(v->vertices);
 free(v->draws);
 return 0;
}
static uint16_t u16(const uint8_t *p){return (uint16_t)(p[0]|(unsigned)p[1]<<8);}
static int16_t s16(const uint8_t *p){return (int16_t)u16(p);}
static uint32_t u32(const uint8_t *p){return (uint32_t)u16(p)|(uint32_t)u16(p+2)<<16;}
static int refuse(hd_stats *s,uint32_t va,const char *fmt,...) {
 va_list ap;
 s->refused_address=va;
 va_start(ap,fmt);
 vsnprintf(s->reason,sizeof s->reason,fmt,ap);
 va_end(ap);
 return 0;
}
static const uint8_t *read_span(const hd_frame *f,uint32_t va,size_t n){
 if(!va || n>UINT32_MAX-va)return NULL;
 return f->read(f->opaque,va,n);
}

/* The PC prepends two viewport controls after sorting. The empty bucket
   head needs only its command byte and link. Each control uses one XY pair. */
uint32_t hd_split_head(const hd_frame *frame){
 if(!frame || !frame->read || (frame->view!=HD_VIEW_LEFT && frame->view!=HD_VIEW_RIGHT))return 0;
 const uint8_t *head=read_span(frame,frame->head,FC_DRAW_COMMAND+1);
 if(!head || head[FC_DRAW_COMMAND])return 0;
 const uint8_t *extent=read_span(frame,u32(head),FC_DRAW_XY+4);
 if(!extent || extent[FC_DRAW_COMMAND]!=8 ||
    u16(extent+FC_DRAW_XY)!=320 || u16(extent+FC_DRAW_XY+2)!=480)return 0;
 const uint8_t *origin=read_span(frame,u32(extent),FC_DRAW_XY+4);
 if(!origin || origin[FC_DRAW_COMMAND]!=16 ||
    u16(origin+FC_DRAW_XY)!=(frame->view==HD_VIEW_RIGHT?320:0) || u16(origin+FC_DRAW_XY+2))return 0;
 return u32(origin);
}

/* A shared sheet number can refer to two different generations while
   the game writes the second camera. Give each view its own copy and
   let the source skip a copy when the known generation still matches. */
static int allocate_source(struct original_sheet *art){
 if(art->source)return 1;
 if(art->no_source)return 0;
 art->source=malloc(FC_PAGE_PIXELS*sizeof *art->source);
 art->no_source=!art->source;
 return !art->no_source;
}
static void snapshot_art(struct camera_storage *view,const hd_frame *frame,
                         hd_texture *page,unsigned sheet,uint32_t pixels,
                         const uint8_t *indices,const uint8_t *palette){
 if(!frame->original || page->rows!=64 || sheet>=FC_TEXTURE_SHEETS)return;
 struct original_sheet *art=&view->art[sheet];
 if(!allocate_source(art))return;
 uint64_t serial=frame->original(sheet,pixels,indices,palette,art->serial,art->source);
 if(!serial)return;
 art->serial=serial;
 page->sheet=sheet;
 page->serial=serial;
 page->original=art->source;
}

/* Keep 4-bit glyph bytes after the expanded page so that both formats
   can compare the next frame against their exact input. */
enum { PALETTE_ROW_BYTES=FC_PAGE_SIDE*2 };
static int allocate_texture(struct cached_texture *t,unsigned format,unsigned rows){
 size_t packed=format==HD_PACKED_4BIT ? FC_PAGE_PIXELS/2 : 0;
 uint8_t *index=malloc(FC_PAGE_PIXELS+packed);
 uint16_t *colors=calloc(rows*256u,sizeof *colors);
 if(!index || !colors){
  free(index);
  free(colors);
  return 0;
 }
 *t=(struct cached_texture){.index=index,.colors=colors,.format=format,.rows=rows};
 return 1;
}

static int same_palette(const uint16_t *colors,const uint8_t *source,unsigned bytes){
 /* The upload uses native 16-bit words. The file supplies little-endian pairs. */
 const uint16_t one=1;
 if(*(const unsigned char *)&one)return !memcmp(colors,source,bytes);
 for(unsigned i=0;i<bytes/2;i++)if(colors[i]!=u16(source+2*i))return 0;
 return 1;
}

static void refresh_texture(struct cached_texture *t,const uint8_t *indices,unsigned index_bytes,
                            const uint8_t *palette,unsigned palette_bytes,hd_stats *stats){
 int packed=t->format==HD_PACKED_4BIT;
 uint8_t *source=packed ? t->index+FC_PAGE_PIXELS : t->index;
 if(t->revision && !memcmp(source,indices,index_bytes) &&
    same_palette(t->colors,palette,palette_bytes)){
  ++stats->cache_hits;
  return;
 }
 memcpy(source,indices,index_bytes);
 if(index_bytes==PC_RADIO_FRAME_BYTES){
  /* The GPU samples a 256-square page. Only the twelve packed rows
     and their two filtering neighbors can be seen by the video quads.
     The wrapped row before V=0 belongs to the top edge. */
  if(!t->revision)memset(source+index_bytes,0,FC_PAGE_PIXELS-index_bytes);
  memcpy(source+index_bytes,indices+index_bytes-PC_RADIO_ROW_BYTES,PC_RADIO_ROW_BYTES);
  memcpy(source+FC_PAGE_PIXELS-PC_RADIO_ROW_BYTES,indices,PC_RADIO_ROW_BYTES);
 }else if(packed){
  for(unsigned i=0;i<index_bytes;i++){
   t->index[2*i]=indices[i]>>4;
   t->index[2*i+1]=indices[i]&15;
  }
 }
 for(unsigned i=0;i<palette_bytes/2;i++)t->colors[i]=u16(palette+i*2);
 ++t->revision; /* Rendering separately tracks the last uploaded revision. */
}

static int texture_for(struct camera_storage *view,const hd_frame *f,const uint8_t *p,
                       int style,hd_stats *s,float *row_base){
 uint32_t px=u32(p+FC_DRAW_PIXELS),pal=u32(p+FC_DRAW_PALETTE),palbase=pal;
 unsigned format=p[FC_DRAW_FORMAT],rows=1;
 *row_base=0;
 if(format!=HD_PACKED_4BIT && format!=HD_INDEXED_8BIT){
  refuse(s,px,"unsupported texture format %u",format);
  return -1;
 }

 unsigned pixel_bytes=format==HD_PACKED_4BIT ? FC_PAGE_PIXELS/2 : FC_PAGE_PIXELS;
 if(fc_radio_owns_texture(f->radio_image,pal,px)){
  const uint8_t *image=read_span(f,f->radio_image,PC_RADIO_RESOURCE_BYTES+4);
  if(!image || !fc_radio_texture_valid(f->radio_image,u32(image),u32(image+PC_RADIO_RESOURCE_BYTES),
                                       pal,px,p[FC_DRAW_COMMAND],format,p[FC_DRAW_SLOT])){
   refuse(s,px,"invalid radio texture");
   return -1;
  }
  pixel_bytes=PC_RADIO_FRAME_BYTES;
 }

 /* Only a complete Cbmp identifies the bank shared by the 64 lighting
    rows. A single palette address alone cannot establish that range. */
 const uint8_t *slots=read_span(f,FC_DRAW_SHEETS,14*4);
 if(pixel_bytes==FC_PAGE_PIXELS && slots && p[FC_DRAW_SLOT]<14){
  uint32_t va=u32(slots+4*p[FC_DRAW_SLOT]);
  const uint8_t *bank=read_span(f,va,64);
  if(bank && u32(bank+40)==va+64 && u32(bank+48)==va+0x10040 && px==va+64){
   uint32_t base=u32(bank+48);
   if(pal>=base && pal<base+64*PALETTE_ROW_BYTES && (pal-base)%PALETTE_ROW_BYTES==0){
    palbase=base;
    rows=64;
    *row_base=(float)((pal-base)/PALETTE_ROW_BYTES);
   }
  }
 }
 if(rows==1 && (style==0x20 || style==0x40)){
  refuse(s,px,"unresolved multirow palette");
  return -1;
 }

 /* A camera sees one snapshot of each page. Later packets can use a
    different row in the same bank without rereading the image. */
 unsigned slot=0;
 for(;slot<view->cached_count;slot++){
  const struct cached_texture *t=&view->cache[slot];
  if(t->pixels!=px || t->palette!=palbase || t->rows!=rows ||
     t->format!=format || t->source_bytes!=pixel_bytes)continue;
  if(t->seen!=view->frame_id)break;
  ++s->cache_hits;
  return (int)t->position;
 }
 unsigned palette_bytes=format==HD_PACKED_4BIT ? 16*2 : rows*PALETTE_ROW_BYTES;
 const uint8_t *indices=read_span(f,px,pixel_bytes);
 const uint8_t *colors=read_span(f,palbase,palette_bytes);
 if(!indices || !colors){
  refuse(s,!indices?px:palbase,"unreadable texture/palette");
  return -1;
 }
 if(slot==HD_MAX_TEXTURES){
  refuse(s,px,"texture cache capacity");
  return -1;
 }
 struct cached_texture *t=&view->cache[slot];
 if(slot==view->cached_count){
  if(!allocate_texture(t,format,rows)){
   refuse(s,px,"texture allocation");
   return -1;
  }
  t->source_bytes=pixel_bytes;
  t->pixels=px;
  t->palette=palbase;
  ++view->cached_count;
 }
 refresh_texture(t,indices,pixel_bytes,colors,palette_bytes,s);
 /* Original art can change independently of index and palette bytes. */
 t->position=view->texture_count++;
 hd_texture *page=&view->textures[t->position];
 *page=(hd_texture){.slot=slot,.indices=t->index,.palette=t->colors,
                    .format=format,.rows=rows,.revision=t->revision};
 snapshot_art(view,f,page,p[FC_DRAW_SLOT],px,indices,colors);
 t->seen=view->frame_id;
 return (int)t->position;
}

static float color_component(unsigned v){return fminf((float)v/128.0f,1.0f);}
enum { PACKET_BLEND_REQUEST=0x08, PACKET_TEXTURED=0x80 };
/* The first four kinds also give the number of input vertices. */
enum {
 PACKET_POINT=1, PACKET_LINE=2, PACKET_TRIANGLE=3, PACKET_QUAD=4,
 PACKET_SCALED_RECT=5, PACKET_SCREEN_RECT=6
};
/* Match the RGB565 software dispatch. Coverage on an indexed face belongs
   to each nonzero sample, so glass and its opaque frame can share a draw. */
static void material(hd_draw *d,const uint8_t *p){
 unsigned command=p[FC_DRAW_COMMAND],style=command&0x70,cls=p[FC_DRAW_BLEND];
 int textured=command&PACKET_TEXTURED,flag=command&PACKET_BLEND_REQUEST;
 d->shade=!textured?HD_SOLID:(style==0x30||style==0x50)?HD_TINTED:HD_INDEXED;
 d->alpha=1;
 d->blend=flag&&cls>=2?cls:0;
 if((command&7)<PACKET_TRIANGLE)return;
 if(!textured){
  /* 40F3E6, 40FECB and 410845 check the blend request again inside the fill. */
  if(flag&&cls==1){d->blend=1;d->alpha=0.5f;}
 }else if(p[FC_DRAW_FORMAT]==HD_PACKED_4BIT){
  /* Packed sprites take 40DDA0, independently of format 7 shading. */
  if(flag&&cls==1){d->shade=HD_MARKED;d->blend=1;}
 }else if(style==0x30||style>=0x60){
  if(flag&&cls!=1){d->shade=HD_FLAT_ADD_SUB;d->blend=cls==2?2:3;}
  else if(flag||style>=0x60){
   /* The 60/70 fallback checks the marker even without the flag. */
   d->shade=style==0x30?HD_MARKED_TINT:HD_MARKED;
   d->blend=1;
  }
 }else if(flag&&cls<2&&style!=0x50){
  /* 40D833 selects modes 3/9. Vertex RGB style 50 takes mode 12. */
  d->shade=HD_MARKED;d->blend=1;
 }
}
int hd_view_width(const hd_presentation *f){return f->view?f->width/2:f->width;}
int hd_source_extent(const hd_presentation *f){return f->view?1280:2560;}
float hd_view_scale(const hd_presentation *f){
 float vertical=f->height/1920.0f;
 return f->aspect==HD_ASPECT_EXPAND?vertical:fminf((float)hd_view_width(f)/hd_source_extent(f),vertical);
}
static void map_xy(const hd_presentation *f,float *x,float *y){
 float scale=hd_view_scale(f);
 *x=(*x-hd_source_extent(f)*0.5f)*scale+hd_view_width(f)*0.5f;*y=(*y-960.0f)*scale+f->height*0.5f;
}
hd_presentation hd_preview_style(const hd_camera *camera,int look,int mode){
 hd_presentation f=camera->presentation;
 f.texture_mode=mode;
 f.details=fc_look_render(look);
 f.edge_hud=look&FC_LOOK_HUD;
 f.surface_shadows=look&FC_LOOK_SHADOW;
 f.smooth_textures=look&FC_LOOK_SMOOTH;
 f.antialias=look&FC_LOOK_AA;
 return f;
}
void hd_reframe(hd_camera *out,hd_vertex *buffer,const hd_camera *camera,
                int width,int height,int look,int mode){
 *out=*camera;
 out->presentation=hd_preview_style(camera,look,mode);
 hd_presentation *to=&out->presentation;
 const hd_presentation *from=&camera->presentation;
 to->width=width;
 to->height=height;
 to->aspect=width*3>height*4?HD_ASPECT_EXPAND:HD_ASPECT_FIT;
 if(from->width==width && from->height==height)return;
 /* Invert map_xy about each local camera centre. Vertical field of
    view is fixed. Keep UV, lighting, draw order and HUD tags intact. */
 double scale=(double)height/from->height;
 int w=hd_view_width(to),old_w=hd_view_width(from);
 out->vertices=buffer;
 for(unsigned i=0;i<camera->vertex_count;i++){
  hd_vertex v=camera->vertices[i];
  v.x=(float)((v.x-old_w*0.5)*scale+w*0.5);
  v.y=(float)(v.y*scale);
  buffer[i]=v;
 }
 /* Screen flashes cover the viewport itself, including the side strips. */
 for(unsigned i=0;i<camera->draw_count;i++){
  const hd_draw *d=camera->draws+i;
  if(d->full_view)for(unsigned j=d->first;j<d->first+d->count;j++)
   buffer[j].x=camera->vertices[j].x>0?(float)w:0;
 }
}
/* Pause can turn either effect on after the draw list and its temporary
   world poses have gone away. Keep a compact table per camera. */
static void snapshot_lights(struct camera_storage *v,const hd_frame *f){
 const struct fc_light_pass *pass=f->lights;
 v->lamp_count=v->lit_terrain=v->lit_units=0;
 v->walls=(struct light_walls){0};
 if(!pass || !f->terrain || !f->terrain->faces || pass->count>FC_LIGHT_LIMIT)return;
 for(unsigned i=0;i<pass->count;i++){
  const struct fc_light_source *s=pass->sources+i;
  if(s->kind==FC_LIGHT_WIDE_GLOW && f->aspect!=HD_ASPECT_EXPAND)continue;
  if(!(s->reach>0))continue;
  v->lamp_rise[v->lamp_count]=s->rise;
  v->reach2[v->lamp_count]=s->reach*s->reach;
  float *out=v->lamps[v->lamp_count++];
  out[0]=s->center.x;out[1]=s->center.y;out[2]=s->center.z;out[3]=1.f/(s->reach*s->reach);
  out[4]=s->rgb[0];out[5]=s->rgb[1];out[6]=s->rgb[2];
  /* The two police lamps nearly touch the hull. A road-strength
     response would turn the cockpit permanently red. */
  out[7]=s->kind==FC_LIGHT_BEACON?0.06f:0.55f;
 }
}
static float outside(float p,int a,int b,int c){
 int lo=a<b?a:b,hi=a>b?a:b;
 if(c<lo)lo=c;
 if(c>hi)hi=c;
 return p<lo?lo-p:p>hi?p-hi:0.f;
}
/* A ramp can have a different normal on each half. Restrict illumination
   to the camera side of that triangle, with one height step of tolerance
   for effects placed on a floor. Test intervening walls per fragment. */
static unsigned light_mask(const struct camera_storage *v,struct fc_light_position eye,
                           const struct fc_terrain_corner *a,const struct fc_terrain_corner *b,
                           const struct fc_terrain_corner *c){
 if(a->depth<=0 || b->depth<=0 || c->depth<=0)return 0;
 float ux=(float)b->x-a->x,uy=(float)b->y-a->y,uz=(float)b->z-a->z;
 float vx=(float)c->x-a->x,vy=(float)c->y-a->y,vz=(float)c->z-a->z;
 float nx=uy*vz-uz*vy,ny=uz*vx-ux*vz,nz=ux*vy-uy*vx;
 float side=nx*((float)eye.x-a->x)+ny*((float)eye.y-a->y)+nz*((float)eye.z-a->z);
 if(side==0)return 0;
 float normal2=nx*nx+ny*ny+nz*nz;
 unsigned mask=0;
 for(unsigned j=0;j<v->lamp_count;j++){
  const float *p=v->lamps[j];
  float dx=outside(p[0],a->x,b->x,c->x),dy=outside(p[1],a->y,b->y,c->y);
  float dz=outside(p[2],a->z,b->z,c->z);
  if(dx*dx+dy*dy+dz*dz>=v->reach2[j])continue;
  float distance=nx*(p[0]-a->x)+ny*(p[1]-a->y)+nz*(p[2]-a->z);
  if(!fc_light_faces_eye(side,distance,normal2,ny,v->lamp_rise[j]))continue;
  mask|=1u<<j;
 }
 return mask;
}
/* The model drawer has already applied the live pose of every joint.
   Undo its quarter-pixel projection, not the actor's rest transform.
   Like the software projector, use the integer reciprocal of packed Z.
   The corner depths stay in packed units for perspective interpolation. */
static int unit_points(const hd_frame *f,uint32_t va,const uint8_t *packet,
                       struct fc_terrain_corner *out,unsigned n){
 const struct fc_impact_pass *pass=f->impacts;
 if(!pass || va<pass->base)return 0;
 unsigned off=va-pass->base;
 if(off%FC_DRAW_PACKET_BYTES || off/FC_DRAW_PACKET_BYTES>=FC_IMPACT_PACKETS)return 0;
 const struct fc_impact_face *face=pass->face+off/FC_DRAW_PACKET_BYTES;
 if(!face->unit || !face->model || face->attachment)return 0;
 const struct fc_light_pass *camera=f->lights;
 int center=f->view?640:1280;
 for(unsigned i=0;i<n;i++){
  int z=face->depth[i];
  if(z<=0)return 0;
  float scale=65536.f/(0x10000000/z);
  float x=(s16(packet+fc_draw_x(0,i))-center)*scale;
  float y=(960-s16(packet+fc_draw_y(0,i)))*scale;
  float world[]={camera->eye.x,camera->eye.y,camera->eye.z};
  for(unsigned k=0;k<3;k++){
   const float *axis=camera->basis[k];
   world[k]+=16.f*(x*axis[0]+y*axis[1]+z*axis[2]);
   if(!(fabsf(world[k])<2147483648.f))return 0;
  }
  out[i]=(struct fc_terrain_corner){(int)world[0],(int)world[1],(int)world[2],z};
 }
 return 1;
}
static void light_surface(struct camera_storage *v,const hd_frame *f,uint32_t va,
                          const uint8_t *packet,hd_vertex *dst,const unsigned *idx,unsigned n){
 const struct fc_terrain_pass *terrain=f->terrain;
 unsigned off=va-terrain->base;
 struct fc_terrain_corner unit[4];
 const struct fc_terrain_corner *p;
 unsigned tag=0;
 if(va>=terrain->base && !(off%FC_DRAW_PACKET_BYTES) && off/FC_DRAW_PACKET_BYTES<terrain->count){
  const struct fc_terrain_polygon *face=terrain->faces+off/FC_DRAW_PACKET_BYTES;
  if(face->count!=n)return;
  p=face->p;
  if(n==4){
   const hd_draw *d=v->draws+v->draw_count-1;
   light_wall_add(&v->walls,v->lamps,v->lamp_count,p,dst->bounds,v->textures[d->tex].indices);
  }
 }else{
  if(!unit_points(f,va,packet,unit,n))return;
  p=unit;
  tag=HD_UNIT_LIGHT;
 }
 for(unsigned t=0;t<n-2;t++,idx+=3,dst+=3){
  unsigned mask=light_mask(v,f->lights->eye,p+idx[0],p+idx[1],p+idx[2]);
  if(!mask)continue;
  if(tag==HD_UNIT_LIGHT)v->lit_units++;
  else v->lit_terrain++;
  for(unsigned k=0;k<3;k++){
   const struct fc_terrain_corner *q=p+idx[k];
   float w=1.f/q->depth;
   float *world=dst[k].shadow.surface;
   world[0]=q->x*w;world[1]=q->y*w;world[2]=q->z*w;world[3]=w;
   dst[k].lights=(uint16_t)(mask|tag);
  }
 }
}
/* flash_rect in view_fade.c writes a full camera rectangle.
   Compare the original packed (x,y) corners before widening it. The source
   width is 2560 for a single camera and 1280 for either half of a split. */
static int is_view_flash(const uint8_t *p,uint32_t right){
 if(p[FC_DRAW_COMMAND]!=0x3c || p[FC_DRAW_FORMAT]!=HD_INDEXED_8BIT || p[FC_DRAW_BLEND]!=2)return 0;
 const uint8_t *xy=p+FC_DRAW_XY;
 const uint32_t bottom=1920u<<16;
 return u32(xy)==0 && u32(xy+4)==right && u32(xy+8)==(bottom|right) && u32(xy+12)==bottom;
}

/* model_glow_begin in rewrite_modelsvc.c emits one such triangle per
   wedge. The fade pass still needs a complete fan and matching terrain. */
static int is_glow_wedge(const uint8_t *p){
 return p[FC_DRAW_COMMAND]==0x5b && p[FC_DRAW_FORMAT]==HD_INDEXED_8BIT && p[FC_DRAW_BLEND]==2;
}

/* Even an untagged draw or a HUD element can block a change of order.
   Keep its bounds, then check whether this face has usable depths. */
static void record_occlusion(struct occlusion_draw *surface,const struct fc_occlusion_pass *pass,
                             uint32_t va,const hd_vertex *v,unsigned n,int hud,int eligible){
 surface->count=(unsigned char)n;
 surface->tag.role=hud?OCC_HUD:OCC_OTHER;
 surface->left=surface->right=v[0].x;
 surface->top=surface->bottom=v[0].y;
 for(unsigned i=0;i<n;i++){
  float x=surface->x[i]=v[i].x,y=surface->y[i]=v[i].y;
  if(x<surface->left)surface->left=x;
  if(x>surface->right)surface->right=x;
  if(y<surface->top)surface->top=y;
  if(y>surface->bottom)surface->bottom=y;
 }
 if(!eligible || va<pass->base)return;
 unsigned off=va-pass->base;
 if(off%FC_DRAW_PACKET_BYTES || off/FC_DRAW_PACKET_BYTES>=FC_OCCLUSION_PACKETS)return;
 const struct fc_occlusion_tag *tag=&pass->tags[off/FC_DRAW_PACKET_BYTES];
 for(unsigned i=0;i<n;i++)if(tag->depth[i]<=0)return;
 surface->tag=*tag;
}

/* Round in the original display mode before projecting into an HD view.
   A horizontal or vertical line at that resolution is discarded. Keeping
   the vertical minimap line here would add a white streak to the HUD. */
static int line_has_extent(const hd_frame *f,const uint8_t *p){
 int x0=(int)floorf(s16(p+fc_draw_x(0,0))*f->source_width/2560.0f);
 int x1=(int)floorf(s16(p+fc_draw_x(0,1))*f->source_width/2560.0f);
 int y0=(int)floorf(s16(p+fc_draw_y(0,0))*f->source_height/1920.0f);
 int y1=(int)floorf(s16(p+fc_draw_y(0,1))*f->source_height/1920.0f);
 return x0!=x1 && y0!=y1;
}

static void decode_vertex(hd_vertex *v,const uint8_t *p,unsigned i,
                          unsigned style,int textured,int shade,float base){
 const uint8_t *uv=p+fc_draw_uv(0,i);
 const uint8_t *colour=p+FC_DRAW_COLOUR;
 v->x=s16(p+fc_draw_x(0,i));
 v->y=s16(p+fc_draw_y(0,i));
 v->u=uv[0];
 v->v=uv[1];
 v->row=base;
 v->r=v->g=v->b=1;
 if(style==0x20 || style==0x40){
  /* A single palette row is rounded down. Per-corner intensities keep
     the fraction until the row is interpolated across the triangle. */
  unsigned intensity=p[fc_draw_colour(0,style==0x20?0:i)];
  float row=intensity/4.0f;
  v->row=base+(style==0x20?floorf(row):row);
  v->r=v->g=v->b=color_component(intensity);
 }else if(shade==HD_MARKED_TINT){
  /* Marked tints retain channel values above 1. */
  v->r=colour[1]/128.0f;
  v->g=colour[2]/128.0f;
  v->b=colour[3]/128.0f;
 }else if(!textured || style==0x10 || style>=0x30){
  if(style==0x50)colour=p+fc_draw_colour(0,i);
  v->r=color_component(colour[1]);
  v->g=color_component(colour[2]);
  v->b=color_component(colour[3]);
 }
}

/* Rectangle packets store a position and an extent. The UV extent
   stays in texels even when the displayed rectangle is twice as wide. */
static void rectangle_vertices(hd_vertex *v,const uint8_t *p,const hd_frame *f,
                               const hd_presentation *view,int textured,int scaled){
 const uint8_t *uv=p+FC_DRAW_UV;
 float x=v[0].x,y=v[0].y,w,h;
 if(textured){
  float size=scaled?2.0f:1.0f;
  w=uv[2]*size;
  h=uv[3]*size;
 }else{
  w=s16(p+fc_draw_x(0,1));
  h=s16(p+fc_draw_y(0,1));
 }
 /* Both cameras share the source mode. Halve only the local projection
    center and destination viewport. Screen-space packets use pixels. */
 if(scaled){
  x*=f->source_width/640.0f;
  y*=f->source_height/480.0f;
  w*=f->source_width/640.0f;
  h*=f->source_height/480.0f;
 }
 static const float dx[]={0,1,1,0},dy[]={0,0,1,1};
 for(unsigned i=0;i<4;i++){
  v[i]=v[0];
  v[i].x=x+dx[i]*w;
  v[i].y=y+dy[i]*h;
  v[i].u=((unsigned)uv[0]+(unsigned)(dx[i]*uv[2]))&255;
  v[i].v=((unsigned)uv[1]+(unsigned)(dy[i]*uv[3]))&255;
  v[i].x*=2560.0f/f->source_width;
  v[i].y*=1920.0f/f->source_height;
  map_xy(view,&v[i].x,&v[i].y);
 }
}

/* Expand in display pixels after projection so thickness follows height.
   Each end of a line carries its own colour and texture coordinates. */
static void line_vertices(hd_vertex *v,int height){
 hd_vertex a=v[0],b=v[1];
 float dx=b.x-a.x,dy=b.y-a.y,len=sqrtf(dx*dx+dy*dy);
 float half=fmaxf(height/480.0f,1)*0.5f;
 float ox=len?-dy/len*half:half,oy=len?dx/len*half:0;
 v[0]=a;v[0].x-=ox;v[0].y-=oy;
 v[1]=b;v[1].x-=ox;v[1].y-=oy;
 v[2]=b;v[2].x+=ox;v[2].y+=oy;
 v[3]=a;v[3].x+=ox;v[3].y+=oy;
}

static int decode_draw_packet(struct camera_storage *r,const hd_frame *f,uint32_t va,const uint8_t *p,
                              hd_stats *s,struct occlusion_draw *surfaces){
 unsigned command=p[FC_DRAW_COMMAND],kind=command&7,style=command&0x70;
 int textured=(command&PACKET_TEXTURED)!=0;
 if(kind==0)return refuse(s,va,"viewport/control packet requires source viewport snapshot");
 if(kind==7)return refuse(s,va,"unsupported primitive/style %u/%02x",kind,style);
 if(p[FC_DRAW_BLEND]>3)return refuse(s,va,"unsupported blend class %u",p[FC_DRAW_BLEND]);
 if(kind==PACKET_LINE && !line_has_extent(f,p)){
  s->skipped++;
  return 1;
 }
 unsigned count=kind==PACKET_TRIANGLE?3:HD_QUAD_VERTICES;
 if(r->draw_count>=HD_MAX_DRAWS || r->vertex_count+count>HD_MAX_VERTICES)return refuse(s,va,"frame draw capacity");
 unsigned n=kind<=PACKET_QUAD?kind:4;
 hd_vertex v[4];
 memset(v,0,sizeof v);
 int tex=-1;
 float base=0;
 if(textured){
  tex=texture_for(r,f,p,style,s,&base);
  if(tex<0)return 0;
 }
 hd_draw *d=&r->draws[r->draw_count++];
 d->first=r->vertex_count;
 d->tex=tex<0?0:(unsigned)tex;
 d->hud=f->hud_side?f->hud_side(va):0;
 material(d,p);
 for(unsigned i=0;i<n;i++)decode_vertex(v+i,p,i,style,textured,d->shade,base);
 if(kind==PACKET_SCALED_RECT || kind==PACKET_SCREEN_RECT){
  rectangle_vertices(v,p,f,&r->retained,textured,kind==PACKET_SCALED_RECT);
 }else{
  for(unsigned i=0;i<n;i++)map_xy(&r->retained,&v[i].x,&v[i].y);
 }
 d->full_view=!d->hud && is_view_flash(p,hd_source_extent(&r->retained));
 if(f->aspect==HD_ASPECT_EXPAND && d->full_view){
  v[0].x=v[3].x=0;
  v[1].x=v[2].x=(float)hd_view_width(&r->retained);
 }
 if(kind==PACKET_POINT){
  float step=f->height/480.0f;
  v[1]=v[0];v[1].x+=step;
  v[2]=v[1];v[2].y+=step;
  v[3]=v[0];v[3].y+=step;
  n=4;
  s->points++;
 }else if(kind==PACKET_LINE){
  line_vertices(v,f->height);
  n=4;
  s->lines++;
 }
 d->polygon=(kind==PACKET_TRIANGLE || kind==PACKET_QUAD) && !d->hud;
 /* A vertex tint can ignore a blend request. A marked palette can
    enable blending without one. Receivers must pass both checks. */
 int opaque_textured=d->polygon && textured && !d->blend && !(p[FC_DRAW_COMMAND]&PACKET_BLEND_REQUEST);
 d->glow_packet=0;
 if(f->terrain && d->polygon){
  if(is_glow_wedge(p)){d->glow_packet=va;r->wedges++;}
  else if(f->fire && kind==PACKET_QUAD && d->blend==HD_ADD &&
          (d->shade==HD_FLAT_ADD_SUB || d->shade==HD_SOLID))d->glow_packet=va;
  else if(opaque_textured && (kind==PACKET_QUAD || (f->impacts && f->impacts->count)))d->glow_packet=va;
 }
 if(f->occlusion)record_occlusion(&surfaces[r->draw_count-1],f->occlusion,va,v,n,d->hud,opaque_textured);
 /* Pause also needs atlas bounds for half-blended and unfiltered draws. */
 d->world_texture=d->polygon && textured && p[FC_DRAW_FORMAT]==HD_INDEXED_8BIT && style<0x60 && d->blend<=1;
 if(d->world_texture){
  r->textures[d->tex].in_world=1;
  uint8_t bounds[4]={255,255,0,0};
  for(unsigned i=0;i<n;i++)for(unsigned j=0;j<2;j++){
   uint8_t coord=p[FC_DRAW_UV+i*2+j];
   if(coord<bounds[j])bounds[j]=coord;
   if(coord>bounds[2+j])bounds[2+j]=coord;
  }
  for(unsigned i=0;i<n;i++)memcpy(v[i].bounds,bounds,4);
 }
 const struct fc_shadow_vertex *sv=NULL;
 if(f->shadows && va>=f->shadows->base){
  unsigned off=va-f->shadows->base;
  if(off%FC_DRAW_PACKET_BYTES==0&&off/FC_DRAW_PACKET_BYTES<8192)sv=f->shadows->packet[off/FC_DRAW_PACKET_BYTES];
 }
 for(unsigned i=0;i<count;i++){
  hd_vertex *dst=&r->vertices[r->vertex_count++];*dst=v[triangle_corners[i]];
  if(sv)dst->shadow=sv[i];
 }
 if(r->lamp_count && d->world_texture && opaque_textured)
  light_surface(r,f,va,p,r->vertices+d->first,triangle_corners,n);
 d->count=count;
 s->triangles+=count/3;
 s->packets++;
 return 1;
}

static int decode_view(hd_scene *scene,struct camera_storage *r,const hd_frame *f,hd_stats *s){
 struct packet_visits *seen=&scene->visits;
 r->retained=(hd_presentation){
  .width=f->width,.height=f->height,.aspect=f->aspect,.view=f->view,
  .smooth_textures=f->smooth_textures,.antialias=f->antialias,
  .surface_shadows=f->surface_shadows,.edge_hud=f->edge_hud,
  .texture_mode=f->texture_mode,.details=f->details
 };
 memcpy(r->retained.clear_rgba,f->clear_rgba,sizeof r->retained.clear_rgba);
 snapshot_lights(r,f);
 if(!++r->frame_id){
  for(unsigned i=0;i<r->cached_count;i++)r->cache[i].seen=0;
  r->frame_id=1;
 }
 r->vertex_count=r->draw_count=r->texture_count=r->wedges=0;
 memset(seen->occupied,0,sizeof seen->occupied);
 unsigned nodes=0;
 uint32_t va=f->head;
 while(va){
  if(nodes==HD_MAX_NODES)return refuse(s,va,"linked traversal capacity");
  if(!visit_packet(seen,va))return refuse(s,va,"linked traversal cycle");
  nodes++;
  const uint8_t *prefix=read_span(f,va,FC_DRAW_COMMAND+1);
  if(!prefix)return refuse(s,va,"unreadable command prefix");
  uint32_t next=u32(prefix);
  if(prefix[FC_DRAW_COMMAND]){
   if((f->world_begin&&va<f->world_begin)||(f->world_end&&va>=f->world_end))s->skipped++;
   else{
    const uint8_t *p=read_span(f,va,FC_DRAW_PACKET_BYTES);
    if(!p)return refuse(s,va,"unreadable command");
    if(!decode_draw_packet(r,f,va,p,s,scene->surfaces))return 0;
   }
  }
  va=next;
 }
 if(!r->draw_count)return refuse(s,0,"no admitted commands");
 int reordered=f->occlusion && occlusion_order(scene->surfaces,r->draw_count,r->order);
 const uint16_t *order=reordered?r->order:NULL;
 unsigned glows=r->wedges<FC_GLOW_WEDGES?0:fc_glow_fade(f->terrain,r->draws,r->vertices,r->draw_count,
                                                       order,hd_view_scale(&r->retained));
 if(f->impacts && f->impacts->count && r->wedges){
  if(!order)for(unsigned i=0;i<r->draw_count;i++)r->order[i]=(uint16_t)i;
  struct impact_mesh m={r->draws,r->vertices,r->order,
                        r->draw_count,r->vertex_count,HD_MAX_DRAWS,HD_MAX_VERTICES};
  impact_overlays(&m,f->impacts,hd_view_scale(&r->retained));
  if(m.draws>r->draw_count){
   order=r->order;
   s->triangles+=(m.vertices-r->vertex_count)/3;
   r->draw_count=m.draws;
   r->vertex_count=m.vertices;
  }
 }
 unsigned casters=f->shadows?f->shadows->count:0;
 if(casters>FC_SHADOW_MAX)return refuse(s,0,"shadow count exceeds capacity");
 if(casters)memcpy(r->casters,f->shadows->transforms,casters*sizeof *r->casters);
 r->result=(hd_camera){
    .presentation=r->retained,.source_width=f->source_width,.source_height=f->source_height,
    .serial=f->serial,.vertices=r->vertices,.draws=r->draws,.order=order,.textures=r->textures,
    .vertex_count=r->vertex_count,.draw_count=r->draw_count,.texture_count=r->texture_count,
    .casters=r->casters,.caster_count=casters,.lamps=r->lamps,.lamp_count=r->lamp_count,
    .walls=r->walls.count?&r->walls.data:NULL,
    .lit_terrain=r->lit_terrain,.lit_units=r->lit_units,.soft_glows=glows
 };
 if(f->fire && f->terrain)fade_fire(f,&r->result,r->vertices);
 return 1;
}

hd_scene *hd_scene_create(int max_size){
 if(max_size<1)return NULL;
 hd_scene *scene=calloc(1,sizeof *scene);
 if(!scene)return NULL;
 if(!allocate_view(&scene->main)){free(scene);return NULL;}
 scene->max_size=max_size;
 return scene;
}

int hd_scene_decode(hd_scene *scene,const hd_frame *f,hd_stats *s){
 hd_stats local;
 if(!s)s=&local;
 memset(s,0,sizeof *s);
 if(!scene)return refuse(s,0,"missing scene");
 int pending=scene->state==LEFT_PENDING;
 scene->state=EMPTY;
 if(!f || !f->read || f->width<1 || f->height<1 ||
    f->width>scene->max_size || f->height>scene->max_size ||
    f->source_width<1 || f->source_height<1 || f->aspect<0 || f->aspect>1 ||
    f->view<HD_VIEW_SINGLE || f->view>HD_VIEW_RIGHT || (f->view && (f->width&1)))
  return refuse(s,0,"invalid frame configuration");
 if(f->view==HD_VIEW_LEFT){
  if(!scene->left){
   scene->left=calloc(1,sizeof *scene->left);
   if(!scene->left || !allocate_view(scene->left)){
    free(scene->left);scene->left=NULL;
    return refuse(s,0,"second camera allocation failed");
   }
  }
  if(!decode_view(scene,scene->left,f,s))return 0;
  scene->state=LEFT_PENDING;
  return HD_BUFFERED;
 }
 if(f->view==HD_VIEW_RIGHT){
  if(!pending)return refuse(s,0,"missing first camera");
  const hd_camera *left=&scene->left->result;
  if(left->serial!=f->serial || left->presentation.width!=f->width ||
     left->presentation.height!=f->height || left->source_width!=f->source_width ||
     left->source_height!=f->source_height)
   return refuse(s,0,"mismatched camera pair");
 }
 if(!decode_view(scene,&scene->main,f,s))return 0;
 scene->state=f->view==HD_VIEW_RIGHT?PAIR_COMPLETE:SINGLE_COMPLETE;
 return 1;
}

const hd_camera *hd_scene_camera(const hd_scene *scene,int view){
 if(!scene)return NULL;
 if(view==HD_VIEW_SINGLE && scene->state==SINGLE_COMPLETE)return &scene->main.result;
 if(view==HD_VIEW_RIGHT && scene->state==PAIR_COMPLETE)return &scene->main.result;
 if(view==HD_VIEW_LEFT && (scene->state==LEFT_PENDING || scene->state==PAIR_COMPLETE))
  return &scene->left->result;
 return NULL;
}

static void release_pages(struct camera_storage *v){
 for(unsigned i=0;i<v->cached_count;i++){
  free(v->cache[i].index);
  free(v->cache[i].colors);
 }
 v->cached_count=0;
 for(unsigned i=0;i<FC_TEXTURE_SHEETS;i++){
  free(v->art[i].source);
  v->art[i]=(struct original_sheet){0};
 }
}

void hd_scene_reset(hd_scene *scene){
 if(!scene)return;
 scene->state=EMPTY;
 release_pages(&scene->main);
 if(scene->left){
  release_pages(scene->left);
  free(scene->left->vertices);
  free(scene->left->draws);
  free(scene->left);
  scene->left=NULL;
 }
}

void hd_scene_destroy(hd_scene *scene){
 if(!scene)return;
 hd_scene_reset(scene);
 free(scene->main.vertices);
 free(scene->main.draws);
 free(scene);
}
