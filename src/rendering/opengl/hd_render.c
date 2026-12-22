/* Portable, synchronous OpenGL consumer of the Windows projected packets.
   No simulation calls, guest stores, platform GL headers, or implicit fallback. */
#include "hd_render.h"
#include "rendering/rewrite_draw_layout.h"
#include "shadow.h"
#include "local_lights.h"
#include "appearance.h"
#include "texture_scale.h"
#include "occlusion_order.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#ifdef _WIN32
#define HD_API __stdcall
#else
#define HD_API
#endif
typedef unsigned GLenum,GLuint,GLbitfield;typedef int GLint,GLsizei;
typedef unsigned char GLboolean,GLubyte;typedef float GLfloat;
typedef ptrdiff_t GLsizeiptr;typedef char GLchar;
#define GLFN(X) \
 X(const GLubyte*,GetString,(GLenum)) X(void,GetIntegerv,(GLenum,GLint*)) \
 X(void,GetFloatv,(GLenum,GLfloat*)) X(void,GetBooleanv,(GLenum,GLboolean*)) \
 X(GLenum,GetError,(void)) X(GLboolean,IsEnabled,(GLenum)) X(void,Enable,(GLenum)) X(void,Disable,(GLenum)) \
 X(GLuint,CreateShader,(GLenum)) X(void,ShaderSource,(GLuint,GLsizei,const GLchar*const*,const GLint*)) \
 X(void,CompileShader,(GLuint)) X(void,GetShaderiv,(GLuint,GLenum,GLint*)) \
 X(void,GetShaderInfoLog,(GLuint,GLsizei,GLsizei*,GLchar*)) X(void,DeleteShader,(GLuint)) \
 X(GLuint,CreateProgram,(void)) X(void,AttachShader,(GLuint,GLuint)) X(void,LinkProgram,(GLuint)) \
 X(void,GetProgramiv,(GLuint,GLenum,GLint*)) X(void,GetProgramInfoLog,(GLuint,GLsizei,GLsizei*,GLchar*)) \
 X(void,DeleteProgram,(GLuint)) X(void,UseProgram,(GLuint)) X(GLint,GetUniformLocation,(GLuint,const GLchar*)) \
 X(void,Uniform4fv,(GLint,GLsizei,const GLfloat*)) X(void,Uniform1i,(GLint,GLint)) X(void,Uniform1f,(GLint,GLfloat)) X(void,Uniform2f,(GLint,GLfloat,GLfloat)) \
 X(void,GenVertexArrays,(GLsizei,GLuint*)) X(void,DeleteVertexArrays,(GLsizei,const GLuint*)) X(void,BindVertexArray,(GLuint)) \
 X(void,GenBuffers,(GLsizei,GLuint*)) X(void,DeleteBuffers,(GLsizei,const GLuint*)) X(void,BindBuffer,(GLenum,GLuint)) \
 X(void,BufferData,(GLenum,GLsizeiptr,const void*,GLenum)) X(void,EnableVertexAttribArray,(GLuint)) \
 X(void,VertexAttribPointer,(GLuint,GLint,GLenum,GLboolean,GLsizei,const void*)) \
 X(void,GenTextures,(GLsizei,GLuint*)) X(void,DeleteTextures,(GLsizei,const GLuint*)) X(void,ActiveTexture,(GLenum)) \
 X(void,BindTexture,(GLenum,GLuint)) X(void,TexParameteri,(GLenum,GLenum,GLint)) \
 X(void,TexImage2D,(GLenum,GLint,GLint,GLsizei,GLsizei,GLint,GLenum,GLenum,const void*)) \
 X(void,PixelStorei,(GLenum,GLint)) X(void,BindSampler,(GLuint,GLuint)) \
 X(void,GenRenderbuffers,(GLsizei,GLuint*)) X(void,DeleteRenderbuffers,(GLsizei,const GLuint*)) X(void,BindRenderbuffer,(GLenum,GLuint)) \
 X(void,RenderbufferStorageMultisample,(GLenum,GLsizei,GLenum,GLsizei,GLsizei)) X(void,FramebufferRenderbuffer,(GLenum,GLenum,GLenum,GLuint)) \
 X(void,BlitFramebuffer,(GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLbitfield,GLenum)) \
 X(void,GenFramebuffers,(GLsizei,GLuint*)) X(void,DeleteFramebuffers,(GLsizei,const GLuint*)) \
 X(void,BindFramebuffer,(GLenum,GLuint)) X(void,FramebufferTexture2D,(GLenum,GLenum,GLenum,GLuint,GLint)) \
 X(GLenum,CheckFramebufferStatus,(GLenum)) X(void,Viewport,(GLint,GLint,GLsizei,GLsizei)) \
 X(void,Scissor,(GLint,GLint,GLsizei,GLsizei)) X(void,ClearColor,(GLfloat,GLfloat,GLfloat,GLfloat)) \
 X(void,Clear,(GLbitfield)) X(void,ColorMask,(GLboolean,GLboolean,GLboolean,GLboolean)) \
 X(void,BlendFuncSeparate,(GLenum,GLenum,GLenum,GLenum)) X(void,BlendEquationSeparate,(GLenum,GLenum)) \
 X(void,DrawArrays,(GLenum,GLint,GLsizei))
struct hd_gl {
#define DECL(ret,name,args) ret (HD_API *name) args;
 GLFN(DECL)
#undef DECL
};
enum { G_TEXTURE_2D=0x0de1,G_TEXTURE0=0x84c0,G_RGBA=0x1908,G_RGBA8=0x8058,
 G_RED_INTEGER=0x8d94,G_R8UI=0x8232,G_R16UI=0x8234,G_UNSIGNED_BYTE=0x1401,G_UNSIGNED_SHORT=0x1403,
 G_FLOAT=0x1406,G_NEAREST=0x2600,G_CLAMP=0x812f,G_MIN_FILTER=0x2801,G_MAG_FILTER=0x2800,G_WRAP_S=0x2802,G_WRAP_T=0x2803,
 G_VERTEX_SHADER=0x8b31,G_FRAGMENT_SHADER=0x8b30,G_COMPILE_STATUS=0x8b81,G_LINK_STATUS=0x8b82,
 G_ARRAY_BUFFER=0x8892,G_ARRAY_BUFFER_BINDING=0x8894,G_STREAM_DRAW=0x88e0,G_TRIANGLES=4,
 G_DRAW_FRAMEBUFFER=0x8ca9,G_READ_FRAMEBUFFER=0x8ca8,G_DRAW_FRAMEBUFFER_BINDING=0x8ca6,G_READ_FRAMEBUFFER_BINDING=0x8caa,
 G_MULTISAMPLE=0x809d,G_MAX_SAMPLES=0x8d57,G_RENDERBUFFER=0x8d41,G_RENDERBUFFER_BINDING=0x8ca7,
 G_COLOR_ATTACHMENT=0x8ce0,G_FRAMEBUFFER_COMPLETE=0x8cd5,G_COLOR_BUFFER_BIT=0x4000,
 G_BLEND=0x0be2,G_DEPTH=0x0b71,G_CULL=0x0b44,G_SCISSOR=0x0c11,G_DITHER=0x0bd0,G_STENCIL=0x0b90,G_SRGB=0x8db9,G_RASTER_DISCARD=0x8c89,
 G_ONE=1,G_ZERO=0,G_SRC_ALPHA=0x0302,G_INV_SRC_ALPHA=0x0303,G_INV_SRC_COLOR=0x0301,G_FUNC_ADD=0x8006,G_FUNC_REVERSE_SUBTRACT=0x800b,
 G_VIEWPORT=0x0ba2,G_SCISSOR_BOX=0x0c10,G_CLEAR_COLOR=0x0c22,G_COLOR_WRITEMASK=0x0c23,
 G_CURRENT_PROGRAM=0x8b8d,G_VERTEX_ARRAY_BINDING=0x85b5,G_ACTIVE_TEXTURE=0x84e0,G_TEXTURE_BINDING_2D=0x8069,G_SAMPLER_BINDING=0x8919,
 G_BLEND_SRC_RGB=0x80c9,G_BLEND_DST_RGB=0x80c8,G_BLEND_SRC_ALPHA=0x80cb,G_BLEND_DST_ALPHA=0x80ca,
 G_BLEND_EQ_RGB=0x8009,G_BLEND_EQ_ALPHA=0x883d,G_UNPACK_ALIGNMENT=0x0cf5,G_UNPACK_ROW_LENGTH=0x0cf2,G_UNPACK_SKIP_ROWS=0x0cf3,G_UNPACK_SKIP_PIXELS=0x0cf4,
 G_MAJOR_VERSION=0x821b,G_MINOR_VERSION=0x821c,G_MAX_TEXTURE_SIZE=0x0d33 };
#define HD_MAX_NODES 8192u
#define HD_MAX_DRAWS 8192u
#define HD_MAX_TEXTURES 128u
/* A triangle uses the first three corners. Every other admitted draw
   expands to one quad. Shadows and lights use the same vertices. */
static const unsigned triangle_corners[]={0,1,2,0,2,3};
enum { HD_QUAD_VERTICES=sizeof triangle_corners/sizeof *triangle_corners };
#define HD_MAX_VERTICES (HD_MAX_DRAWS*HD_QUAD_VERTICES)
struct vertex {
 float x,y,u,v,r,g,b,row;
 struct fc_shadow_vertex shadow;
 uint8_t bounds[4];
 uint16_t lights;
};
/* Fragment shader modes. Only the last two read coverage from a palette. */
enum { SOLID, INDEXED, TINTED, FLAT_ADD_SUB, MARKED, MARKED_TINT };
struct draw {
 unsigned first,count,tex;
 int shade,blend,hud,polygon,world_texture;
 float alpha;
 uint32_t glow_packet;
};
#include "glow_fade.h"
/* The ten map sheets and one shared sheet have one owner per GL context.
   The following entry in the PC table is a mesh pointer. */
enum { ART_SHEETS=FC_TEXTURE_SHEETS, TEXTURE_UNITS=3 };
struct art_page {
 uint16_t *source;
 uint64_t serial;
 GLuint gl;
 int mode,no_source;
};
struct texture {
 uint32_t pixels,palette;unsigned rows,format;GLuint index_gl,palette_gl;
 uint8_t *index;uint16_t *colors;unsigned seen,valid,in_world;
 struct art_page *art;
 uint64_t serial;
};
/* Drawing a decoded view needs only these values and the owned data
   below. The guest reader, callbacks and effect passes end at decode. */
struct presentation {
 int width,height,aspect,view;
 uint8_t clear_rgba[4];
 int smooth_textures,antialias,surface_shadows,edge_hud,texture_mode,details;
};
/* The next camera reuses the same guest addresses, including palettes.
   Keep independent, owned snapshots and share one set of GL targets. */
struct view_data {
 struct art_page *art;
 float casters[FC_SHADOW_MAX][8];
 float lamps[FC_LIGHT_LIMIT][8]; /* XYZ, inverse reach squared, RGB, reach */
 float lamp_rise[FC_LIGHT_LIMIT]; /* CPU receiver test only */
 unsigned lamp_count,lit_faces;
 unsigned caster_count,frame_id;
 unsigned wedges,soft_glows;
 struct presentation retained;
 struct texture textures[HD_MAX_TEXTURES];unsigned nt;
 struct vertex *vertices;struct draw *draws;unsigned nv,nd;
 struct occlusion_draw surfaces[HD_MAX_DRAWS];
 uint16_t order[HD_MAX_DRAWS];int reordered;
};
/* The world filter is a five-tap shader. Keep its extra sampling and the
   enlarged page lookup out of the default indexed program entirely. */
enum { PAGE_DETAIL=1, SOFT_FILTER=2, MATERIAL_DETAILS=4, PROGRAM_COUNT=8 };
struct hd_program {
 GLuint id;
 GLint shadow_u,casters_u,detail_u,viewport_u,shade_u,alpha_u,hud_u;
 GLint glow_u,lighting_u,lamps_u;
 unsigned primed;
 int failed;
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
enum { TARGET_COUNT=2 };
struct hd_render {
 struct hd_gl gl;GLuint vao,vbo,targets[TARGET_COUNT],fbos[TARGET_COUNT];
 int published,target_w[TARGET_COUNT],target_h[TARGET_COUNT],max_size;
 struct hd_program programs[PROGRAM_COUNT];
 hd_enlarge enlarge;
 struct art_page art[ART_SHEETS];
 GLuint ms_fbo,ms_color;int ms_w,ms_h,ms_disabled;
 struct view_data main,*left;
 enum { NO_PREVIEW, LEFT_BUFFERED, CAN_PREVIEW } frame_state;
 uint32_t left_serial;
 int left_source_width,left_source_height;
 struct packet_visits visits;
};
static int allocate_view(struct view_data *v){
 v->vertices=malloc(HD_MAX_VERTICES*sizeof *v->vertices);
 v->draws=malloc(HD_MAX_DRAWS*sizeof *v->draws);
 if(v->vertices && v->draws)return 1;
 free(v->vertices);free(v->draws);v->vertices=NULL;v->draws=NULL;return 0;
}
static uint16_t u16(const uint8_t *p){return (uint16_t)(p[0]|(unsigned)p[1]<<8);}
static int16_t s16(const uint8_t *p){return (int16_t)u16(p);}
static uint32_t u32(const uint8_t *p){return (uint32_t)u16(p)|(uint32_t)u16(p+2)<<16;}
static int refuse(hd_stats *s,uint32_t va,const char *fmt,...) {
 if(s){s->refused_address=va;va_list ap;va_start(ap,fmt);vsnprintf(s->reason,sizeof s->reason,fmt,ap);va_end(ap);}return 0;
}
struct gl_state {GLint fbo[2],vp[4],sc[4],prog,vao,buffer,active,tex[TEXTURE_UNITS],sampler[TEXTURE_UNITS],blend[6],unpack[4];GLfloat clear[4];GLboolean mask[4],enabled[8];};
static const GLenum caps[]={G_BLEND,G_DEPTH,G_CULL,G_SCISSOR,G_DITHER,G_STENCIL,G_SRGB,G_RASTER_DISCARD};
static const GLenum blend_states[]={G_BLEND_SRC_RGB,G_BLEND_DST_RGB,G_BLEND_SRC_ALPHA,G_BLEND_DST_ALPHA,G_BLEND_EQ_RGB,G_BLEND_EQ_ALPHA};
static const GLenum unpack_states[]={G_UNPACK_ALIGNMENT,G_UNPACK_ROW_LENGTH,G_UNPACK_SKIP_ROWS,G_UNPACK_SKIP_PIXELS};
static void save_state(struct hd_gl *g,struct gl_state *s){
 g->GetIntegerv(G_DRAW_FRAMEBUFFER_BINDING,&s->fbo[0]);g->GetIntegerv(G_READ_FRAMEBUFFER_BINDING,&s->fbo[1]);
 g->GetIntegerv(G_VIEWPORT,s->vp);g->GetIntegerv(G_SCISSOR_BOX,s->sc);g->GetFloatv(G_CLEAR_COLOR,s->clear);g->GetBooleanv(G_COLOR_WRITEMASK,s->mask);
 g->GetIntegerv(G_CURRENT_PROGRAM,&s->prog);g->GetIntegerv(G_VERTEX_ARRAY_BINDING,&s->vao);g->GetIntegerv(G_ARRAY_BUFFER_BINDING,&s->buffer);
 g->GetIntegerv(G_ACTIVE_TEXTURE,&s->active);
 for(int i=0;i<TEXTURE_UNITS;i++){g->ActiveTexture(G_TEXTURE0+i);g->GetIntegerv(G_TEXTURE_BINDING_2D,&s->tex[i]);g->GetIntegerv(G_SAMPLER_BINDING,&s->sampler[i]);}
 for(int i=0;i<8;i++)s->enabled[i]=g->IsEnabled(caps[i]);
 for(int i=0;i<6;i++)g->GetIntegerv(blend_states[i],&s->blend[i]);
 for(int i=0;i<4;i++)g->GetIntegerv(unpack_states[i],&s->unpack[i]);
}
static void restore_state(struct hd_gl *g,const struct gl_state *s){
 g->BindFramebuffer(G_DRAW_FRAMEBUFFER,s->fbo[0]);g->BindFramebuffer(G_READ_FRAMEBUFFER,s->fbo[1]);
 g->Viewport(s->vp[0],s->vp[1],s->vp[2],s->vp[3]);g->Scissor(s->sc[0],s->sc[1],s->sc[2],s->sc[3]);
 g->ClearColor(s->clear[0],s->clear[1],s->clear[2],s->clear[3]);g->ColorMask(s->mask[0],s->mask[1],s->mask[2],s->mask[3]);
 g->UseProgram(s->prog);g->BindVertexArray(s->vao);g->BindBuffer(G_ARRAY_BUFFER,s->buffer);
 for(int i=0;i<TEXTURE_UNITS;i++){g->ActiveTexture(G_TEXTURE0+i);g->BindTexture(G_TEXTURE_2D,s->tex[i]);g->BindSampler(i,s->sampler[i]);}g->ActiveTexture(s->active);
 for(int i=0;i<8;i++){if(s->enabled[i])g->Enable(caps[i]);else g->Disable(caps[i]);}
 g->BlendFuncSeparate(s->blend[0],s->blend[1],s->blend[2],s->blend[3]);g->BlendEquationSeparate(s->blend[4],s->blend[5]);
 for(int i=0;i<4;i++)g->PixelStorei(unpack_states[i],s->unpack[i]);
}
_Static_assert(FC_LIGHT_LIMIT==12,"Update the shader uniform array and source mask together");
static const char *vertex_shader=
 "#version 330 core\nlayout(location=0)in vec2 p;layout(location=1)in vec2 t;layout(location=2)in vec3 c;layout(location=3)in float q;"
 "layout(location=6)in vec4 limits;flat out ivec4 region;"
 "layout(location=7)in float lights;flat out int light_mask;"
 "layout(location=4)in vec4 surface;layout(location=5)in vec4 cast_ids;"
 "out vec4 pos;flat out ivec4 shadow_ids;"
 "uniform vec2 viewport;uniform float hud_offset;out vec2 uv;out vec3 rgb;out float row;void main(){gl_Position=vec4((p.x+hud_offset)*2.0/viewport.x-1.0,1.0-p.y*2.0/viewport.y,0,1);uv=t;rgb=c;row=q;region=ivec4(limits);pos=surface;shadow_ids=ivec4(cast_ids);light_mask=int(lights);}";
static const char *fragment_shader=
 "uniform usampler2D indices;uniform usampler2D palette;uniform int shade;uniform float alpha;"
 "uniform bool cast_shadows;uniform vec4 casters[192];in vec4 pos;flat in ivec4 shadow_ids;"
 "flat in ivec4 region;uniform usampler2D art;"
 "in vec2 uv;in vec3 rgb;in float row;out vec4 out_color;"
 /* Modes 6/7 at 40D8F7 clamp the tint to 127 and use the five-bit
    product table. 40E460 instead keeps all eight tint bits, then clamps
    the product. Both omit the low green bit from the source color. */
 "vec3 color(uint v){"
 "if(shade==3||shade==5){uvec3 q=uvec3((v>>11u)&31u,(v>>6u)&31u,v&31u);"
 "uvec3 m=uvec3(round(rgb*128.0));"
 "if(shade==3)q=(q*(min(m,uvec3(127u))>>2u))>>5u;"
 "else q=min((q*m)>>7u,uvec3(31u));"
 "return vec3(float(q.r)/31.0,float(q.g*2u)/63.0,float(q.b)/31.0);}"
 "if(shade==4)v&=~32u;"
 "return vec3(float((v>>11u)&31u)/31.0,float((v>>5u)&63u)/63.0,float(v&31u)/31.0);}"
 /* Enlarged texels have one source pixel of support. At the edges of a
    face use its exact PC colour from the appended 256x256 source block.
    Never mix the unrelated cell on the opposite side of the UV bound.
    Match fc_stream_lit for all 64 light levels. The original palette
    still owns index zero, the half-blend flag and the spare green bit. */
 /* The supported densities divide a page exactly. Coordinates here
    are nonnegative, so taps need no variable integer division. */
 "int pageShift(){return detail==4?2:detail==2?1:0;}"
 "vec3 resolve(ivec2 p,ivec2 tc,int y,uint v){"
 /* With MSAA the centre of a covered fragment can lie outside the
    polygon. Keep the original result there, even on a narrow UV strip. */
 "if(detail==0||any(lessThan(tc,region.xy))||any(greaterThan(tc,region.zw)))return color(v);"
 "if(detail>1 && (any(lessThanEqual(tc,region.xy))||any(greaterThanEqual(tc,region.zw))))"
 " p=ivec2(tc.x+(tc.y&(detail-1))*256,detail*256+(tc.y>>pageShift()));"
 "uint px=texelFetch(art,p,0).r;"
 "uvec3 q=uvec3((px>>10u)&31u,(px>>5u)&31u,px&31u);"
 "q=min((q*uint(y)+16u)>>5u,uvec3(31u));"
 "return color((q.r<<11u)|(q.g<<6u)|q.b|(v&32u));}"
 /* Soft filtering, if requested, operates on the chosen density. */
 "vec3 tap(ivec2 p,int y,uint v,vec3 center,int n){"
 "p=clamp(p,region.xy*n,(region.zw+1)*n-1);ivec2 tc=p>>pageShift();"
 "uint i=texelFetch(indices,tc,0).r;if(i==0u)return center;"
 "uint w=texelFetch(palette,ivec2(int(i),y),0).r;"
 "if(shade>=4&&((v^w)&32u)!=0u)return center;return resolve(p,tc,y,w);}"
 "void main(){vec3 c=rgb;float a=alpha;"
 "if(shade!=0){ivec2 tc=ivec2(floor(uv))&ivec2(255);uint ix=texelFetch(indices,tc,0).r;if(ix==0u)discard;"
 "int py=clamp(int(floor(row)),0,textureSize(palette,0).y-1);uint v=texelFetch(palette,ivec2(int(ix),py),0).r;"
 "if(shade>=4&&(v&32u)!=0u)a=0.5;"
 "int n=max(1,detail);vec2 st=uv*float(n);"
 "c=resolve(tc*n+ivec2(fract(uv)*float(n)),tc,py,v);"
 "if(filter_world && region.z>region.x && region.w>region.y){"
 "ivec2 p=ivec2(floor(st-0.5));vec2 d=fract(st-0.5);"
 "vec3 u=mix(tap(p,py,v,c,n),tap(p+ivec2(1,0),py,v,c,n),d.x);"
 "vec3 l=mix(tap(p+ivec2(0,1),py,v,c,n),tap(p+ivec2(1,1),py,v,c,n),d.x);"
 "c=mix(c,mix(u,l,d.y),0.65);}if(shade==2)c*=rgb;}"
 /* Recover the hit on the actual triangle, independently of screen size.
    Bound the response in the available headroom of each colour channel.
    Black ink stays black, overlapping flashes retain the floor pattern. */
 "\n#ifdef MATERIAL_DETAILS\n"
 "if(local_lights && light_mask!=0 && pos.w>0.0){"
 "vec3 world=pos.xyz/pos.w;vec3 light=vec3(0);"
 "int mask=light_mask;for(int k=0;mask!=0 && k<24;k+=2,mask>>=1){"
 "if((mask&1)==0)continue;vec4 src=lamps[k];vec3 d=world-src.xyz;"
 "float v=max(0.0,1.0-dot(d,d)*src.w);light+=lamps[k+1].rgb*(v*v);}"
 "vec3 gain=light*c;c+=max(vec3(0.0),1.0-c)*(gain/(1.0+gain));}\n"
 "#endif\n"
 /* Preserve the octagonal support and the fade to each receiver. A large
    ground unit covers most of the linear ramp. Keep more contrast toward
    its rim, rolling back to a softer profile as the caster climbs. Multiply
    colors to keep detail in dark streets and cap each caster's opacity. */
 "if(cast_shadows && shadow_ids.x>0){"
 "vec3 world=pos.xyz/pos.w;"
 "for(int i=0;i<4;i++){int k=2*(shadow_ids[i]-1);if(k<0)break;"
 "vec4 ctr=casters[k];vec4 mat=casters[k+1];vec2 delta=world.xz-ctr.xz;"
 "vec2 v=abs(vec2(dot(mat.xy,delta),dot(mat.zw,delta)));"
 "float r=max(v.x,v.y)+min(v.x,v.y)/3.0;"
 "float coverage=(1.0-smoothstep(256.0,512.0,world.y-ctr.y))*clamp(1.0+(world.y-ctr.y)/65536.0,0.0,1.0);"
 "float contact=1.0-smoothstep(4096.0,16384.0,ctr.y-world.y);"
 "float profile=max(0.0,1.0-r*mix(r,r*r,contact));"
 "c*=1.0-min(0.80,ctr.w*mix(1.20,1.52,contact))*profile*coverage;}}"
 /* Only reduce light on a verified terrain crossing. A small recovery
    on the hidden side keeps gaps in a later occluder visible. */
 "\n#ifdef MATERIAL_DETAILS\n"
 "if(soft_glow&&shade==0&&pos.w<0.0)c*=smoothstep(0.0,1.0,max(pos.x,-4.0*pos.x));\n"
 "#endif\n"
 "out_color=vec4(clamp(c,0,1),a);}";
static GLuint shader(struct hd_gl *g,GLenum type,const char **source,int count,char *error,size_t n){
 GLuint id=g->CreateShader(type);
 if(!id)return 0;
 g->ShaderSource(id,count,source,NULL);
 g->CompileShader(id);
 GLint ok=0;g->GetShaderiv(id,G_COMPILE_STATUS,&ok);
 if(ok)return id;
 g->GetShaderInfoLog(id,(GLsizei)n,NULL,error);
 g->DeleteShader(id);
 return 0;
}
static GLuint link_program(struct hd_gl *g,const char *vertex,const char **fragments,int count,
                           char *error,size_t n){
 char log[1024]={0};
 GLuint vs=shader(g,G_VERTEX_SHADER,&vertex,1,log,sizeof log);
 GLuint fs=vs?shader(g,G_FRAGMENT_SHADER,fragments,count,log,sizeof log):0;
 GLuint id=fs?g->CreateProgram():0;
 if(id){
  g->AttachShader(id,vs);g->AttachShader(id,fs);g->LinkProgram(id);
  GLint linked=0;g->GetProgramiv(id,G_LINK_STATUS,&linked);
  if(!linked){
   g->GetProgramInfoLog(id,sizeof log,NULL,log);
   g->DeleteProgram(id);id=0;
  }
 }
 if(vs)g->DeleteShader(vs);
 if(fs)g->DeleteShader(fs);
 if(!id){
  if(error&&n)snprintf(error,n,"%s",log);
  else fprintf(stderr,"HD program failed: %s\n",log);
 }
 return id;
}
static unsigned program_flags(int mode,int smooth,int details){
 return (mode?PAGE_DETAIL:0)|(smooth?SOFT_FILTER:0)|(details?MATERIAL_DETAILS:0);
}
/* Caller owns the current GL state. Keep a failed optional variant out of
   the draw loop and retain the mandatory indexed path. */
static struct hd_program *program_for(hd_render *r,unsigned flags,char *error,size_t n){
 struct hd_program *p=&r->programs[flags];
 if(p->id)return p;
 if(p->failed)return NULL;
 struct hd_gl *g=&r->gl;
 const char *fragment[]={"#version 330 core\n",
  flags&PAGE_DETAIL?"uniform int detail;":"const int detail=0;",
  flags&SOFT_FILTER?"const bool filter_world=true;":"const bool filter_world=false;",
  flags&MATERIAL_DETAILS?"\n#define MATERIAL_DETAILS\nuniform bool soft_glow,local_lights;"
                         "uniform vec4 lamps[24];flat in int light_mask;\n":"",
  fragment_shader};
 p->id=link_program(g,vertex_shader,fragment,sizeof fragment/sizeof *fragment,error,n);
 if(!p->id){
  p->failed=1;
  if(flags)fprintf(stderr,"HD shader variant %u unavailable, keeping indexed rendering\n",flags);
  return NULL;
 }
 g->UseProgram(p->id);
 g->Uniform1i(g->GetUniformLocation(p->id,"indices"),0);
 g->Uniform1i(g->GetUniformLocation(p->id,"palette"),1);
 g->Uniform1i(g->GetUniformLocation(p->id,"art"),2);
 p->detail_u=g->GetUniformLocation(p->id,"detail");
 p->glow_u=g->GetUniformLocation(p->id,"soft_glow");
 p->lighting_u=g->GetUniformLocation(p->id,"local_lights");
 p->lamps_u=g->GetUniformLocation(p->id,"lamps[0]");
 p->shadow_u=g->GetUniformLocation(p->id,"cast_shadows");
 p->casters_u=g->GetUniformLocation(p->id,"casters[0]");
 p->hud_u=g->GetUniformLocation(p->id,"hud_offset");
 p->viewport_u=g->GetUniformLocation(p->id,"viewport");
 p->shade_u=g->GetUniformLocation(p->id,"shade");
 p->alpha_u=g->GetUniformLocation(p->id,"alpha");
 return p;
}
hd_render *hd_render_create(hd_get_proc loader,char *error,size_t n){
 if(error&&n)*error=0;
 if(!loader)return NULL;
 hd_render *r=calloc(1,sizeof *r);if(!r)return NULL;
#define LOAD(ret,name,args) do {void *p=loader("gl"#name);memcpy(&r->gl.name,&p,sizeof p);if(!p){if(error&&n)snprintf(error,n,"missing gl%s",#name);free(r);return NULL;}}while(0);
 GLFN(LOAD)
#undef LOAD
 struct hd_gl *g=&r->gl;GLint major=0,minor=0;g->GetIntegerv(G_MAJOR_VERSION,&major);g->GetIntegerv(G_MINOR_VERSION,&minor);
 if(major<3||(major==3&&minor<3)){if(error&&n)snprintf(error,n,"OpenGL3.3 required");free(r);return NULL;}
 g->GetIntegerv(G_MAX_TEXTURE_SIZE,&r->max_size);struct gl_state state;save_state(g,&state);
 if(!program_for(r,0,error,n)){restore_state(g,&state);hd_render_shutdown(r);return NULL;}
 r->main.art=r->art;
 g->GenVertexArrays(1,&r->vao);g->GenBuffers(1,&r->vbo);g->BindVertexArray(r->vao);g->BindBuffer(G_ARRAY_BUFFER,r->vbo);
 for(unsigned i=0;i<4;i++){int sizes[]={2,2,3,1};size_t offsets[]={0,2,4,7};g->EnableVertexAttribArray(i);g->VertexAttribPointer(i,sizes[i],G_FLOAT,0,sizeof(struct vertex),(void*)(offsets[i]*sizeof(float)));}
 g->EnableVertexAttribArray(4);g->VertexAttribPointer(4,4,G_FLOAT,0,sizeof(struct vertex),(void*)offsetof(struct vertex,shadow.surface));
 g->EnableVertexAttribArray(5);g->VertexAttribPointer(5,4,G_UNSIGNED_BYTE,0,sizeof(struct vertex),(void*)offsetof(struct vertex,shadow.ids));
 g->EnableVertexAttribArray(6);g->VertexAttribPointer(6,4,G_UNSIGNED_BYTE,0,sizeof(struct vertex),(void*)offsetof(struct vertex,bounds));
 g->EnableVertexAttribArray(7);g->VertexAttribPointer(7,1,G_UNSIGNED_SHORT,0,sizeof(struct vertex),(void*)offsetof(struct vertex,lights));
 restore_state(g,&state);
 if(!allocate_view(&r->main)){if(error&&n)snprintf(error,n,"renderer storage allocation failed");hd_render_shutdown(r);return NULL;}
 return r;
}
void hd_render_set_enlarger(hd_render *r,hd_enlarge enlarge){
 if(r)r->enlarge=enlarge;
}
static const uint8_t *read_span(const hd_frame *f,uint32_t va,size_t n){if(!va||n>UINT32_MAX-va)return NULL;return f->read(f->opaque,va,n);}
/* This is the last point at which the loader may be consulted. The two
   views can share a page only while their source generations agree. */
static int allocate_source(struct art_page *art){
 if(art->source)return 1;
 if(art->no_source)return 0;
 art->source=malloc(FC_PAGE_PIXELS*sizeof *art->source);
 art->no_source=!art->source;
 return !art->no_source;
}
static void snapshot_art(struct view_data *view,const hd_frame *frame,
                         struct texture *t,unsigned slot,const uint8_t *indices,
                         const uint8_t *palette) {
 t->art=NULL;
 if(!frame->original || t->rows!=64 || slot>=ART_SHEETS)return;
 struct art_page *art=&view->art[slot];
 if(!allocate_source(art))return;
 uint64_t serial=frame->original(slot,t->pixels,indices,palette,art->serial,art->source);
 if(!serial)return;
 if(serial!=art->serial){
  art->serial=serial;
  art->mode=FC_TEXTURE_ORIGINAL;
 }
 t->art=art;
 t->serial=serial;
}
/* Every view owns the pixels submitted to GL. The indexed page is already
   the source image. Keep 4-bit font bytes after the expanded page so that
   both formats can compare the next frame against their exact input. */
enum { PACKED_4BIT=3, INDEXED_8BIT=7, PALETTE_ROW_BYTES=256*2 };
static int allocate_texture(struct texture *t,unsigned format,unsigned rows){
 size_t packed=format==PACKED_4BIT ? FC_PAGE_PIXELS/2 : 0;
 uint8_t *index=malloc(FC_PAGE_PIXELS+packed);
 uint16_t *colors=calloc(rows*256u,sizeof *colors);
 if(!index || !colors){
  free(index);
  free(colors);
  return 0;
 }
 *t=(struct texture){.index=index,.colors=colors,.format=format,.rows=rows};
 return 1;
}

static int same_palette(const uint16_t *colors,const uint8_t *source,unsigned bytes){
 /* The upload uses native 16-bit words. The file supplies little-endian pairs. */
 const uint16_t one=1;
 if(*(const unsigned char *)&one)return !memcmp(colors,source,bytes);
 for(unsigned i=0;i<bytes/2;i++)if(colors[i]!=u16(source+2*i))return 0;
 return 1;
}

static void refresh_texture(struct texture *t,const uint8_t *indices,unsigned index_bytes,
                            const uint8_t *palette,unsigned palette_bytes,hd_stats *stats){
 int packed=t->format==PACKED_4BIT;
 uint8_t *source=packed ? t->index+FC_PAGE_PIXELS : t->index;
 if(t->valid && !memcmp(source,indices,index_bytes) &&
    same_palette(t->colors,palette,palette_bytes)){
  ++stats->cache_hits;
  return;
 }
 memcpy(source,indices,index_bytes);
 if(packed){
  for(unsigned i=0;i<index_bytes;i++){
   t->index[2*i]=indices[i]>>4;
   t->index[2*i+1]=indices[i]&15;
  }
 }
 for(unsigned i=0;i<palette_bytes/2;i++)t->colors[i]=u16(palette+i*2);
 t->valid=0; /* The next draw must upload the new page. */
}

static int texture_for(struct view_data *view,const hd_frame *f,const uint8_t *p,
                       int style,hd_stats *s,float *row_base){
 uint32_t px=u32(p+FC_DRAW_PIXELS),pal=u32(p+FC_DRAW_PALETTE),palbase=pal;
 unsigned format=p[FC_DRAW_FORMAT],rows=1;
 *row_base=0;
 if(format!=PACKED_4BIT && format!=INDEXED_8BIT){
  refuse(s,px,"unsupported texture format %u",format);
  return -1;
 }

 /* Only a complete Cbmp identifies the bank shared by the 64 lighting
    rows. A single palette address alone cannot establish that range. */
 const uint8_t *slots=read_span(f,FC_DRAW_SHEETS,14*4);
 if(format==INDEXED_8BIT && slots && p[FC_DRAW_SLOT]<14){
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
 for(;slot<view->nt;slot++){
  const struct texture *t=&view->textures[slot];
  if(t->pixels!=px || t->palette!=palbase || t->rows!=rows || t->format!=format)continue;
  if(t->seen!=view->frame_id)break;
  ++s->cache_hits;
  return (int)slot;
 }
 unsigned pixel_bytes=format==PACKED_4BIT ? FC_PAGE_PIXELS/2 : FC_PAGE_PIXELS;
 unsigned palette_bytes=format==PACKED_4BIT ? 16*2 : rows*PALETTE_ROW_BYTES;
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
 struct texture *t=&view->textures[slot];
 if(slot==view->nt){
  if(!allocate_texture(t,format,rows)){
   refuse(s,px,"texture allocation");
   return -1;
  }
  t->pixels=px;
  t->palette=palbase;
  ++view->nt;
 }
 refresh_texture(t,indices,pixel_bytes,colors,palette_bytes,s);
 /* The loader's original art can change independently of the GL page. */
 snapshot_art(view,f,t,p[FC_DRAW_SLOT],indices,colors);
 t->seen=view->frame_id;
 t->in_world=0;
 return (int)slot;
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
static void material(struct draw *d,const uint8_t *p){
 unsigned command=p[FC_DRAW_COMMAND],style=command&0x70,cls=p[FC_DRAW_BLEND];
 int textured=command&PACKET_TEXTURED,flag=command&PACKET_BLEND_REQUEST;
 d->shade=!textured?SOLID:(style==0x30||style==0x50)?TINTED:INDEXED;
 d->alpha=1;
 d->blend=flag&&cls>=2?cls:0;
 if((command&7)<PACKET_TRIANGLE)return;
 if(!textured){
  /* 40F3E6, 40FECB and 410845 check the blend request again inside the fill. */
  if(flag&&cls==1){d->blend=1;d->alpha=0.5f;}
 }else if(p[FC_DRAW_FORMAT]==PACKED_4BIT){
  /* Packed sprites take 40DDA0, independently of format 7 shading. */
  if(flag&&cls==1){d->shade=MARKED;d->blend=1;}
 }else if(style==0x30||style>=0x60){
  if(flag&&cls!=1){d->shade=FLAT_ADD_SUB;d->blend=cls==2?2:3;}
  else if(flag||style>=0x60){
   /* The 60/70 fallback checks the marker even without the flag. */
   d->shade=style==0x30?MARKED_TINT:MARKED;
   d->blend=1;
  }
 }else if(flag&&cls<2&&style!=0x50){
  /* 40D833 selects modes 3/9. Vertex RGB style 50 takes mode 12. */
  d->shade=MARKED;d->blend=1;
 }
}
static int view_width(const struct presentation *f){return f->view?f->width/2:f->width;}
static int source_extent(const struct presentation *f){return f->view?1280:2560;}
static float view_scale(const struct presentation *f){
 float vertical=f->height/1920.0f;
 return f->aspect==HD_ASPECT_EXPAND?vertical:fminf((float)view_width(f)/source_extent(f),vertical);
}
static void map_xy(const struct presentation *f,float *x,float *y){
 float scale=view_scale(f);
 *x=(*x-source_extent(f)*0.5f)*scale+view_width(f)*0.5f;*y=(*y-960.0f)*scale+f->height*0.5f;
}
/* Pause can turn either effect on after the draw list and its temporary
   world poses have gone away. Keep a compact table per camera. */
static void snapshot_lights(struct view_data *v,const hd_frame *f){
 const struct fc_light_pass *pass=f->lights;
 v->lamp_count=v->lit_faces=0;
 if(!pass || !f->terrain || !f->terrain->faces || pass->count>FC_LIGHT_LIMIT)return;
 for(unsigned i=0;i<pass->count;i++){
  const struct fc_light_source *s=pass->sources+i;
  if(s->kind==FC_LIGHT_WIDE_GLOW && f->aspect!=HD_ASPECT_EXPAND)continue;
  if(!(s->reach>0))continue;
  v->lamp_rise[v->lamp_count]=s->rise;
  float *out=v->lamps[v->lamp_count++];
  out[0]=s->center.x;out[1]=s->center.y;out[2]=s->center.z;out[3]=1.f/(s->reach*s->reach);
  out[4]=s->rgb[0];out[5]=s->rgb[1];out[6]=s->rgb[2];out[7]=s->reach;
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
   for effects placed on a floor. A separate intervening wall is not tested. */
static unsigned light_mask(const struct view_data *v,struct fc_light_position eye,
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
  if(dx*dx+dy*dy+dz*dz>=p[7]*p[7])continue;
  float distance=nx*(p[0]-a->x)+ny*(p[1]-a->y)+nz*(p[2]-a->z);
  if(!fc_light_faces_eye(side,distance,normal2,ny,v->lamp_rise[j]))continue;
  mask|=1u<<j;
 }
 return mask;
}
static void light_terrain(struct view_data *v,const hd_frame *f,uint32_t va,
                          struct vertex *dst,const unsigned *idx,unsigned n){
 const struct fc_terrain_pass *terrain=f->terrain;
 if(va<terrain->base)return;
 unsigned off=va-terrain->base;
 if(off%FC_DRAW_PACKET_BYTES || off/FC_DRAW_PACKET_BYTES>=terrain->count)return;
 const struct fc_terrain_polygon *face=terrain->faces+off/FC_DRAW_PACKET_BYTES;
 if(face->count!=n)return;
 for(unsigned t=0;t<n-2;t++,idx+=3,dst+=3){
  const struct fc_terrain_corner *p=face->p;
  unsigned mask=light_mask(v,f->lights->eye,p+idx[0],p+idx[1],p+idx[2]);
  if(!mask)continue;
  v->lit_faces++;
  for(unsigned k=0;k<3;k++){
   const struct fc_terrain_corner *q=p+idx[k];
   float w=1.f/q->depth;
   float *world=dst[k].shadow.surface;
   world[0]=q->x*w;world[1]=q->y*w;world[2]=q->z*w;world[3]=w;
   dst[k].lights=(uint16_t)mask;
  }
 }
}
/* fc_guest_flashrect in rewrite_viewloop.c writes a full camera rectangle.
   Compare the original packed (x,y) corners before widening it. The source
   width is 2560 for a single camera and 1280 for either half of a split. */
static int is_view_flash(const uint8_t *p,uint32_t right){
 if(p[FC_DRAW_COMMAND]!=0x3c || p[FC_DRAW_FORMAT]!=INDEXED_8BIT || p[FC_DRAW_BLEND]!=2)return 0;
 const uint8_t *xy=p+FC_DRAW_XY;
 const uint32_t bottom=1920u<<16;
 return u32(xy)==0 && u32(xy+4)==right && u32(xy+8)==(bottom|right) && u32(xy+12)==bottom;
}

/* model_glow_begin in rewrite_modelsvc.c emits one such triangle per
   wedge. The fade pass still needs a complete fan and matching terrain. */
static int is_glow_wedge(const uint8_t *p){
 return p[FC_DRAW_COMMAND]==0x5b && p[FC_DRAW_FORMAT]==INDEXED_8BIT && p[FC_DRAW_BLEND]==2;
}

/* Even an untagged draw or a HUD element can block a change of order.
   Keep its bounds, then check whether this face has usable depths. */
static void record_occlusion(struct occlusion_draw *surface,const struct fc_occlusion_pass *pass,
                             uint32_t va,const struct vertex *v,unsigned n,int hud,int eligible){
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

static void decode_vertex(struct vertex *v,const uint8_t *p,unsigned i,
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
 }else if(shade==MARKED_TINT){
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
static void rectangle_vertices(struct vertex *v,const uint8_t *p,const hd_frame *f,
                               const struct presentation *view,int textured,int scaled){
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
static void line_vertices(struct vertex *v,int height){
 struct vertex a=v[0],b=v[1];
 float dx=b.x-a.x,dy=b.y-a.y,len=sqrtf(dx*dx+dy*dy);
 float half=fmaxf(height/480.0f,1)*0.5f;
 float ox=len?-dy/len*half:half,oy=len?dx/len*half:0;
 v[0]=a;v[0].x-=ox;v[0].y-=oy;
 v[1]=b;v[1].x-=ox;v[1].y-=oy;
 v[2]=b;v[2].x+=ox;v[2].y+=oy;
 v[3]=a;v[3].x+=ox;v[3].y+=oy;
}

static int decode_draw_packet(struct view_data *r,const hd_frame *f,uint32_t va,const uint8_t *p,hd_stats *s){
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
 if(r->nd>=HD_MAX_DRAWS || r->nv+count>HD_MAX_VERTICES)return refuse(s,va,"frame draw capacity");
 unsigned n=kind<=PACKET_QUAD?kind:4;
 struct vertex v[4];
 memset(v,0,sizeof v);
 int tex=-1;
 float base=0;
 if(textured){
  tex=texture_for(r,f,p,style,s,&base);
  if(tex<0)return 0;
 }
 struct draw *d=&r->draws[r->nd++];
 d->first=r->nv;
 d->tex=tex<0?0:(unsigned)tex;
 d->hud=f->hud_side?f->hud_side(va):0;
 material(d,p);
 for(unsigned i=0;i<n;i++)decode_vertex(v+i,p,i,style,textured,d->shade,base);
 if(kind==PACKET_SCALED_RECT || kind==PACKET_SCREEN_RECT){
  rectangle_vertices(v,p,f,&r->retained,textured,kind==PACKET_SCALED_RECT);
 }else{
  for(unsigned i=0;i<n;i++)map_xy(&r->retained,&v[i].x,&v[i].y);
 }
 if(f->aspect==HD_ASPECT_EXPAND && !d->hud && is_view_flash(p,source_extent(&r->retained))){
  v[0].x=v[3].x=0;
  v[1].x=v[2].x=(float)view_width(&r->retained);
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
  else if(kind==PACKET_QUAD && opaque_textured)d->glow_packet=va;
 }
 if(f->occlusion)record_occlusion(&r->surfaces[r->nd-1],f->occlusion,va,v,n,d->hud,opaque_textured);
 /* Pause also needs atlas bounds for half-blended and unfiltered draws. */
 d->world_texture=d->polygon && textured && p[FC_DRAW_FORMAT]==INDEXED_8BIT && style<0x60 && d->blend<=1;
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
  struct vertex *dst=&r->vertices[r->nv++];*dst=v[triangle_corners[i]];
  if(sv)dst->shadow=sv[i];
 }
 if(r->lamp_count && d->world_texture && opaque_textured)
  light_terrain(r,f,va,r->vertices+d->first,triangle_corners,n);
 d->count=count;s->triangles+=count/3;s->packets++;return 1;
}
static void tex_parameters(struct hd_gl *g){g->TexParameteri(G_TEXTURE_2D,G_MIN_FILTER,G_NEAREST);g->TexParameteri(G_TEXTURE_2D,G_MAG_FILTER,G_NEAREST);g->TexParameteri(G_TEXTURE_2D,G_WRAP_S,G_CLAMP);g->TexParameteri(G_TEXTURE_2D,G_WRAP_T,G_CLAMP);}
static int target(hd_render *r,int i,int w,int h,hd_stats *s){
 struct hd_gl *g=&r->gl;if(!r->targets[i])g->GenTextures(1,&r->targets[i]);if(!r->fbos[i])g->GenFramebuffers(1,&r->fbos[i]);
 g->BindTexture(G_TEXTURE_2D,r->targets[i]);tex_parameters(g);g->TexImage2D(G_TEXTURE_2D,0,G_RGBA8,w,h,0,G_RGBA,G_UNSIGNED_BYTE,NULL);
 g->BindFramebuffer(G_DRAW_FRAMEBUFFER,r->fbos[i]);g->FramebufferTexture2D(G_DRAW_FRAMEBUFFER,G_COLOR_ATTACHMENT,G_TEXTURE_2D,r->targets[i],0);
 /* TexImage2D may already have replaced the old storage. Only cache a
    verified size, and handle any error here before optional MSAA setup. */
 int complete=g->CheckFramebufferStatus(G_DRAW_FRAMEBUFFER)==G_FRAMEBUFFER_COMPLETE;
 GLenum error=g->GetError();
 r->target_w[i]=r->target_h[i]=0;
 if(error)return refuse(s,0,"OpenGL error %04x",error);
 if(!complete)return refuse(s,0,"framebuffer incomplete");
 r->target_w[i]=w;r->target_h[i]=h;
 return 1;
}
static void free_samples(hd_render *r){
 if(r->ms_color)r->gl.DeleteRenderbuffers(1,&r->ms_color);
 if(r->ms_fbo)r->gl.DeleteFramebuffers(1,&r->ms_fbo);
 r->ms_color=r->ms_fbo=0;
}
/* Acquire one extra color surface only when requested. A failed
   allocation leaves normal single-sample rendering available. */
static int samples(hd_render *r,int w,int h){
 if(r->ms_disabled)return 0;
 struct hd_gl *g=&r->gl;
 if(r->ms_color && r->ms_w==w && r->ms_h==h){
  g->BindFramebuffer(G_DRAW_FRAMEBUFFER,r->ms_fbo);
  return 1;
 }
 free_samples(r);
 GLint max=0,rb=0;
 g->GetIntegerv(G_MAX_SAMPLES,&max);
 if(max>=4){
  g->GetIntegerv(G_RENDERBUFFER_BINDING,&rb);
  g->GenRenderbuffers(1,&r->ms_color);
  g->BindRenderbuffer(G_RENDERBUFFER,r->ms_color);
  g->RenderbufferStorageMultisample(G_RENDERBUFFER,4,G_RGBA8,w,h);
  g->BindRenderbuffer(G_RENDERBUFFER,rb);
  g->GenFramebuffers(1,&r->ms_fbo);
  g->BindFramebuffer(G_DRAW_FRAMEBUFFER,r->ms_fbo);
  g->FramebufferRenderbuffer(G_DRAW_FRAMEBUFFER,G_COLOR_ATTACHMENT,G_RENDERBUFFER,r->ms_color);
  int complete=g->CheckFramebufferStatus(G_DRAW_FRAMEBUFFER)==G_FRAMEBUFFER_COMPLETE;
  if(!g->GetError() && complete){
   r->ms_w=w;r->ms_h=h;
   fprintf(stderr,"HD polygon smoothing 4x %dx%d\n",w,h);
   return 1;
  }
  free_samples(r);
 }
 r->ms_disabled=1;
 fprintf(stderr,"HD polygon smoothing unavailable, continuing without MSAA\n");
 return 0;
}
/* Generate once per source generation and requested mode, never per draw.
   The unchanged PC page follows the enlarged square so a boundary
   sample never needs to borrow a pixel from an adjacent atlas cell.
   Both local cameras can use this upload. Original needs no extra image. */
static void prepare_art(hd_render *r,struct art_page *a,int mode,hd_stats *s,
                         const uint8_t *indices,const uint8_t *neutral){
 unsigned scale=fc_texture_scale(mode);
 if(!scale || a->mode==mode || a->mode==-mode)return;
 struct hd_gl *g=&r->gl;
 unsigned width=256*scale,height=width+(scale>1?256/scale:0);
 unsigned bytes=width*height*sizeof(uint16_t);
 a->mode=-mode; /* A failed optional allocation must not retry every frame. */
 if(height>(unsigned)r->max_size){s->art_failures++;return;}
 uint16_t *image=a->source;
 if(scale>1){
  image=malloc(bytes);
  if(!image){s->art_failures++;return;}
  if(r->enlarge)r->enlarge(image,a->source,indices,neutral,mode);
  else fc_art_enlarge(image,a->source,indices,neutral,mode);
  memcpy(image+width*width,a->source,FC_PAGE_PIXELS*sizeof *image);
 }
 if(!a->gl)g->GenTextures(1,&a->gl);
 g->ActiveTexture(G_TEXTURE0+2);
 g->BindTexture(G_TEXTURE_2D,a->gl);
 tex_parameters(g);
 g->TexImage2D(G_TEXTURE_2D,0,G_R16UI,(int)width,(int)height,0,G_RED_INTEGER,G_UNSIGNED_SHORT,image);
 if(image!=a->source)free(image);
 if(g->GetError() || !a->gl){
  if(a->gl)g->DeleteTextures(1,&a->gl);
  a->gl=0;
  s->art_failures++;
  return;
 }
 a->mode=mode;
 s->art_uploads++;
 s->art_bytes+=bytes;
}

/* Mission entry and Pause are the only production upload points. The
   first camera might see just a few sheets. Include the rest now so a
   turn or a newly spawned vehicle can never trigger reconstruction. */
void hd_render_prepare(hd_render *r,int mode,const fc_texture_page pages[ART_SHEETS],hd_stats *s){
 if(!s)return;
 memset(s,0,sizeof *s);
 if(!r || !pages || !fc_texture_scale(mode))return;
 struct hd_gl *g=&r->gl;
 struct gl_state state;
 save_state(g,&state);
 g->PixelStorei(G_UNPACK_ALIGNMENT,1);
 for(int i=1;i<4;i++)g->PixelStorei(unpack_states[i],0);
 if(g->GetError()){
  s->art_failures++;
 }else for(unsigned i=0;i<ART_SHEETS;i++){
  const fc_texture_page *page=&pages[i];
  if(!page->serial)continue;
  struct art_page *a=&r->art[i];
  if(!page->source || !page->indices || !page->neutral || !allocate_source(a)){
   s->art_failures++;
   continue;
  }
  if(a->serial!=page->serial){
   memcpy(a->source,page->source,FC_PAGE_PIXELS*sizeof *a->source);
   a->serial=page->serial;
   a->mode=FC_TEXTURE_ORIGINAL;
  }
  prepare_art(r,a,mode,s,page->indices,page->neutral);
 }
 restore_state(g,&state);
}

/* A held frame only needs the world sheets it actually references. */
static void prepare_view_art(hd_render *r,struct view_data *v,int mode,hd_stats *s){
 if(!mode)return;
 for(unsigned i=0;i<v->nt;i++){
  struct texture *t=&v->textures[i];
  if(t->in_world && t->seen==v->frame_id && t->art && t->art->serial==t->serial)
   prepare_art(r,t->art,mode,s,t->index,(const uint8_t *)(t->colors+32*256));
 }
}

static void set_blend(struct hd_gl *g,int blend){
 if(!blend){g->Disable(G_BLEND);return;}
 g->Enable(G_BLEND);
 g->BlendEquationSeparate(blend==3?G_FUNC_REVERSE_SUBTRACT:G_FUNC_ADD,G_FUNC_ADD);
 if(blend==1)g->BlendFuncSeparate(G_SRC_ALPHA,G_INV_SRC_ALPHA,G_ZERO,G_ONE);
 else g->BlendFuncSeparate(G_ONE,G_ONE,G_ZERO,G_ONE);
}
/* Some drivers wait until the first draw with a particular combination
   of program, blend equation and sample count. A subtractive effect may
   first appear minutes into play. Exercise all four states on one pixel
   before the mission starts. Do not touch the live or held scene. */
static int prepare_blends(hd_render *r,unsigned flags,int enlarged,int aa){
 struct hd_gl *g=&r->gl;
 unsigned bit=1u<<(2*enlarged+aa);
 if(r->programs[flags].primed&bit)return 0;
 struct gl_state state;
 save_state(g,&state);
 GLint rb=0;
 int samples_on=g->IsEnabled(G_MULTISAMPLE);
 g->GetIntegerv(G_RENDERBUFFER_BINDING,&rb);
 GLuint fbo=0,color=0,tex[TEXTURE_UNITS]={0};
 int draws=-1;
 struct hd_program *p=program_for(r,flags,NULL,0);
 if(!p)goto done;
 g->GenRenderbuffers(1,&color);g->GenFramebuffers(1,&fbo);
 if(!color || !fbo)goto done;
 g->BindRenderbuffer(G_RENDERBUFFER,color);
 g->RenderbufferStorageMultisample(G_RENDERBUFFER,aa?4:0,G_RGBA8,1,1);
 g->BindFramebuffer(G_DRAW_FRAMEBUFFER,fbo);
 g->FramebufferRenderbuffer(G_DRAW_FRAMEBUFFER,G_COLOR_ATTACHMENT,G_RENDERBUFFER,color);
 if(g->CheckFramebufferStatus(G_DRAW_FRAMEBUFFER)!=G_FRAMEBUFFER_COMPLETE)goto done;
 for(int i=0;i<8;i++)g->Disable(caps[i]);
 g->ColorMask(1,1,1,1);
 g->Viewport(0,0,1,1);
 g->PixelStorei(G_UNPACK_ALIGNMENT,1);
 for(int i=1;i<4;i++)g->PixelStorei(unpack_states[i],0);
 /* Mesa specializes even texelFetch by sampler format and power-of-two
    dimensions. Only enlarged pages have the appended source rows. */
 g->GenTextures(TEXTURE_UNITS,tex);
 for(int i=0;i<TEXTURE_UNITS;i++){
  if(!tex[i])goto done;
  g->ActiveTexture(G_TEXTURE0+i);
  g->BindSampler(i,0);g->BindTexture(G_TEXTURE_2D,tex[i]);
  tex_parameters(g);
  int height=(i==2 && enlarged)?3:4;
  g->TexImage2D(G_TEXTURE_2D,0,i?G_R16UI:G_R8UI,4,height,0,G_RED_INTEGER,i?G_UNSIGNED_SHORT:G_UNSIGNED_BYTE,NULL);
 }
 struct vertex tri[3]={{.x=0,.y=0},{.x=3,.y=0},{.x=0,.y=3}};
 g->BindVertexArray(r->vao);g->BindBuffer(G_ARRAY_BUFFER,r->vbo);
 g->BufferData(G_ARRAY_BUFFER,sizeof tri,tri,G_STREAM_DRAW);
 g->UseProgram(p->id);
 g->Uniform2f(p->viewport_u,1,1);g->Uniform1f(p->hud_u,0);
 g->Uniform1i(p->shade_u,SOLID);g->Uniform1i(p->shadow_u,0);
 g->Uniform1f(p->alpha_u,1);
 for(int coverage=0;coverage<=aa;coverage++){
  if(coverage)g->Enable(G_MULTISAMPLE);else g->Disable(G_MULTISAMPLE);
  for(int blend=0;blend<4;blend++){
   set_blend(g,blend);
   g->DrawArrays(G_TRIANGLES,0,3);
  }
 }
 draws=(aa+1)*4;
done:
 if(g->GetError())draws=-1;
 g->DeleteTextures(TEXTURE_UNITS,tex);
 if(fbo)g->DeleteFramebuffers(1,&fbo);
 if(color)g->DeleteRenderbuffers(1,&color);
 g->BindRenderbuffer(G_RENDERBUFFER,rb);
 if(samples_on)g->Enable(G_MULTISAMPLE);else g->Disable(G_MULTISAMPLE);
 restore_state(g,&state);
 if(draws>=0)p->primed|=bit;
 return draws;
}
int hd_render_prepare_effects(hd_render *r,int mode,int look){
 if(!r || (unsigned)mode>=FC_TEXTURE_COUNT)return -1;
 /* The tactical map uses the original program. In split screen one
    player can open it while the other is still using MSAA. */
 unsigned flags=program_flags(mode,look&FC_LOOK_SMOOTH,fc_look_details(look));
 int aa=!!(look&FC_LOOK_AA) && !r->ms_disabled;
 if(aa){
  GLint max=0;r->gl.GetIntegerv(G_MAX_SAMPLES,&max);
  aa=max>=4;
 }
 int enlarged=fc_texture_scale(mode)>1;
 int map=prepare_blends(r,0,0,0);
 int pair=aa && flags?prepare_blends(r,0,0,1):0;
 int scene=(flags||aa)?prepare_blends(r,flags,enlarged,aa):0;
 /* The final screen draws use the resolved target, even with MSAA. */
 int hud=aa?prepare_blends(r,flags,enlarged,0):0;
 if(map<0 || pair<0 || scene<0 || hud<0)return -1;
 return map+pair+scene+hud;
}
static const struct draw *ordered_draw(const struct view_data *v,unsigned i){
 return &v->draws[v->reordered?v->order[i]:i];
}
static void draw_view(hd_render *r,struct view_data *v,const struct presentation *f,hd_stats *s,GLuint resolve){
 struct hd_gl *g=&r->gl;
 struct hd_program *p=program_for(r,program_flags(f->texture_mode,f->smooth_textures,f->details),NULL,0);
 if(!p){
  s->missing_details|=f->details;
  p=program_for(r,program_flags(f->texture_mode,f->smooth_textures,0),NULL,0);
  if(!p)p=&r->programs[0];
  s->art_failures++;
 }
 int width=view_width(f),x=f->view==HD_VIEW_RIGHT?width:0;
 int sw=width,sh=f->height;
 g->Viewport(x,0,width,f->height);
 /* A primitive can straddle the local camera frustum. Never let it
    overwrite the other player, including the fitted tactical map. */
 if(f->view || f->aspect==HD_ASPECT_FIT){
  if(f->aspect==HD_ASPECT_FIT){
   float scale=view_scale(f);
   sw=(int)lroundf(source_extent(f)*scale);sh=(int)lroundf(1920*scale);
  }
  g->Enable(G_SCISSOR);g->Scissor(x+(width-sw)/2,(f->height-sh)/2,sw,sh);
 }
 int cover=resolve && g->IsEnabled(G_MULTISAMPLE);
 g->UseProgram(p->id);g->Uniform2f(p->viewport_u,(float)width,(float)f->height);g->BindVertexArray(r->vao);g->BindBuffer(G_ARRAY_BUFFER,r->vbo);g->BufferData(G_ARRAY_BUFFER,v->nv*sizeof *v->vertices,v->vertices,G_STREAM_DRAW);
 for(unsigned i=0;i<v->nt;i++){struct texture *t=&v->textures[i];if(t->seen!=v->frame_id)continue;s->textures++;
  if(!t->valid){
   if(!t->index_gl)g->GenTextures(1,&t->index_gl);
   if(!t->palette_gl)g->GenTextures(1,&t->palette_gl);
   g->ActiveTexture(G_TEXTURE0);g->BindTexture(G_TEXTURE_2D,t->index_gl);tex_parameters(g);g->TexImage2D(G_TEXTURE_2D,0,G_R8UI,256,256,0,G_RED_INTEGER,G_UNSIGNED_BYTE,t->index);
   if(t->rows){g->ActiveTexture(G_TEXTURE0+1);g->BindTexture(G_TEXTURE_2D,t->palette_gl);tex_parameters(g);g->TexImage2D(G_TEXTURE_2D,0,G_R16UI,256,t->rows,0,G_RED_INTEGER,G_UNSIGNED_SHORT,t->colors);}t->valid=1;s->uploads++;
  }
 }
 /* Shift complete HUD groups by the exact added margin, leaving all decoded
    positions intact for the opposite presentation of the same frame. */
 float margin=fmaxf(0,(3*f->width-4*f->height)/(f->view?12.0f:6.0f));
 int casting=f->surface_shadows && v->caster_count;
 g->Uniform1i(p->shadow_u,casting);
 if(p->glow_u>=0){
  int glow=(f->details&FC_LOOK_GLOW)!=0;
  g->Uniform1i(p->glow_u,glow);
  if(glow)s->soft_glows+=v->soft_glows;
 }
 if(p->lighting_u>=0){
  int lighting=(f->details&FC_LOOK_DYNAMIC) && v->lamp_count;
  g->Uniform1i(p->lighting_u,lighting);
  if(lighting){
   g->Uniform4fv(p->lamps_u,2*v->lamp_count,v->lamps[0]);
   s->light_sources+=v->lamp_count;
   s->lit_faces+=v->lit_faces;
  }
 }
 if(casting)g->Uniform4fv(p->casters_u,2*v->caster_count,v->casters[0]);
 /* Keep the same sampler formats as the prepared draw even when this
    view starts with an untextured effect. Every binding cache is local
    to this camera. Never reorder packets to group them by material. */
 int last_hud=3,last_detail=-1,last_shade=-1,last_blend=-1;
 float last_alpha=-1;
 const struct texture *last_texture=NULL;
 GLuint last_art=0;
 if(f->texture_mode && p->detail_u>=0){
  for(int i=0;i<ART_SHEETS;i++){
   if(r->art[i].mode!=f->texture_mode || !r->art[i].gl)continue;
   last_art=r->art[i].gl;
   g->ActiveTexture(G_TEXTURE0+2);g->BindTexture(G_TEXTURE_2D,last_art);
   break;
  }
 }
 /* Switching off multisampling on a multisampled target can leave
    some samples of an earlier world edge visible through blended
    glyphs. Resolve this camera once, just after its last polygon.
    Keep interleaved commands in place and the final HUD pixel sharp. */
 unsigned end=v->nd;
 if(resolve){
  if(!f->antialias)end=0;
  while(end && !ordered_draw(v,end-1)->polygon)end--;
 }
 for(unsigned i=0;i<=v->nd;i++){
  if(resolve && i==end){
   g->Disable(G_SCISSOR);
   g->BindFramebuffer(G_READ_FRAMEBUFFER,r->ms_fbo);
   g->BindFramebuffer(G_DRAW_FRAMEBUFFER,resolve);
   g->BlitFramebuffer(x,0,x+width,f->height,x,0,x+width,f->height,G_COLOR_BUFFER_BIT,G_NEAREST);
   if(f->view || f->aspect==HD_ASPECT_FIT)g->Enable(G_SCISSOR);
  }
  if(i==v->nd)break;
  const struct draw *d=ordered_draw(v,i);
  if(casting&&v->vertices[d->first].shadow.ids[0]==FC_SHADOW_FAN)continue;
  if(d->shade!=last_shade){g->Uniform1i(p->shade_u,d->shade);last_shade=d->shade;}
  if(resolve && cover!=(f->antialias && d->polygon)){
   cover=f->antialias && d->polygon;
   if(cover)g->Enable(G_MULTISAMPLE);else g->Disable(G_MULTISAMPLE);
  }
  if(last_hud!=d->hud){
   last_hud=d->hud;
   /* Each camera supplies half of the radio banner. Even when a
      tactical map is fitted, those two strips meet at the divider.
      Keep the rest of the map inside its original rectangle. */
   int seam=f->view && (d->hud==2 || d->hud==-2);
   int edge=seam?d->hud/2:(f->edge_hud && f->aspect==HD_ASPECT_EXPAND?d->hud:0);
   if(f->view && sw!=width){
    if(seam)g->Scissor(x,0,width,f->height);
    else g->Scissor(x+(width-sw)/2,(f->height-sh)/2,sw,sh);
   }
   g->Uniform1f(p->hud_u,margin*edge);
  }
  int detail=0;
  if(f->texture_mode && p->detail_u>=0 && d->world_texture){
   struct texture *t=&v->textures[d->tex];
   struct art_page *art=t->art;
   if(art && art->serial==t->serial && art->mode==f->texture_mode && art->gl){
    if(last_art!=art->gl){
     g->ActiveTexture(G_TEXTURE0+2);
     g->BindTexture(G_TEXTURE_2D,art->gl);
     last_art=art->gl;
    }
    detail=(int)fc_texture_scale(art->mode);
    s->art_draws++;
   }else if(art)s->art_deferred++;
  }
  if(detail!=last_detail){g->Uniform1i(p->detail_u,detail);last_detail=detail;}
  if(d->shade && last_texture!=&v->textures[d->tex]){
   last_texture=&v->textures[d->tex];
   g->ActiveTexture(G_TEXTURE0);g->BindTexture(G_TEXTURE_2D,last_texture->index_gl);
   g->ActiveTexture(G_TEXTURE0+1);g->BindTexture(G_TEXTURE_2D,last_texture->palette_gl);
  }
  if(d->alpha!=last_alpha){g->Uniform1f(p->alpha_u,d->alpha);last_alpha=d->alpha;}
  if(last_blend!=d->blend){set_blend(g,d->blend);last_blend=d->blend;}
  g->DrawArrays(G_TRIANGLES,d->first,d->count);
 }
}
static int draw_frame(hd_render *r,const struct presentation *f,const struct presentation *left,
                      hd_stats *s,int dest,int preview){
 struct hd_gl *g=&r->gl;struct gl_state state;save_state(g,&state);
 for(int i=0;i<8;i++)g->Disable(caps[i]);
 g->ColorMask(1,1,1,1);
 for(int i=0;i<TEXTURE_UNITS;i++){g->ActiveTexture(G_TEXTURE0+i);g->BindSampler(i,0);}g->PixelStorei(G_UNPACK_ALIGNMENT,1);for(int i=1;i<4;i++)g->PixelStorei(unpack_states[i],0);
 g->ActiveTexture(G_TEXTURE0);
 if(r->target_w[dest]!=f->width||r->target_h[dest]!=f->height||!r->targets[dest]){
  if(!target(r,dest,f->width,f->height,s)){restore_state(g,&state);return -1;}
 }else g->BindFramebuffer(G_DRAW_FRAMEBUFFER,r->fbos[dest]);
 int smooth=f->antialias || (left && left->antialias);
 int aa=smooth && samples(r,f->width,f->height);
 s->msaa=!!aa;
 if(!aa && smooth)g->BindFramebuffer(G_DRAW_FRAMEBUFFER,r->fbos[dest]);
 if(!smooth && r->ms_color)free_samples(r);
 int prior=aa && g->IsEnabled(G_MULTISAMPLE);
 g->ClearColor(f->clear_rgba[0]/255.0f,f->clear_rgba[1]/255.0f,f->clear_rgba[2]/255.0f,f->clear_rgba[3]/255.0f);
 g->Clear(G_COLOR_BUFFER_BIT);
 /* Optional images may fall back to the original. Never mistake a
    framebuffer or required index/palette failure for such a fallback. */
 if(preview && (f->texture_mode || (left && left->texture_mode))){
  GLenum pending=g->GetError();
  if(pending){
   restore_state(g,&state);
   snprintf(s->reason,sizeof s->reason,"OpenGL error %04x",pending);
   return -1;
  }
  if(left)prepare_view_art(r,r->left,left->texture_mode,s);
  prepare_view_art(r,&r->main,f->texture_mode,s);
 }
 GLuint resolve=aa?r->fbos[dest]:0;
 if(left){
  draw_view(r,r->left,left,s,resolve);
  if(aa)g->BindFramebuffer(G_DRAW_FRAMEBUFFER,r->ms_fbo);
 }
 draw_view(r,&r->main,f,s,resolve);
 if(aa){
  if(prior)g->Enable(G_MULTISAMPLE);else g->Disable(G_MULTISAMPLE);
  g->Disable(G_SCISSOR);
 }
 GLenum err=g->GetError();restore_state(g,&state);
 if(err){snprintf(s->reason,sizeof s->reason,"OpenGL error %04x",err);return -1;}
 return 1;
}
static int decode_view(struct view_data *r,const hd_frame *f,hd_stats *s,struct packet_visits *seen){
 r->retained=(struct presentation){
  .width=f->width,.height=f->height,.aspect=f->aspect,.view=f->view,
  .smooth_textures=f->smooth_textures,.antialias=f->antialias,
  .surface_shadows=f->surface_shadows,.edge_hud=f->edge_hud,
  .texture_mode=f->texture_mode,.details=f->details
 };
 memcpy(r->retained.clear_rgba,f->clear_rgba,sizeof r->retained.clear_rgba);
 snapshot_lights(r,f);
 r->frame_id++;if(!r->frame_id){for(unsigned i=0;i<r->nt;i++)r->textures[i].seen=0;r->frame_id=1;}
 r->nv=r->nd=r->wedges=0;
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
    if(!decode_draw_packet(r,f,va,p,s))return 0;
   }
  }
  va=next;
 }
 if(!r->nd)return refuse(s,0,"no admitted commands");
 r->reordered=f->occlusion && occlusion_order(r->surfaces,r->nd,r->order);
 r->soft_glows=r->wedges<FC_GLOW_WEDGES?0:fc_glow_fade(f->terrain,r->draws,r->vertices,r->nd,
                                                         r->reordered?r->order:NULL,view_scale(&r->retained));
 r->caster_count=f->shadows?f->shadows->count:0;
 if(r->caster_count>FC_SHADOW_MAX)return refuse(s,0,"shadow count exceeds capacity");
 if(r->caster_count)memcpy(r->casters,f->shadows->transforms,r->caster_count*sizeof *r->casters);
 return 1;
}
int hd_render_frame(hd_render *r,const hd_frame *f,hd_stats *s){
 hd_stats local;if(!s)s=&local;memset(s,0,sizeof *s);
 if(!r)return refuse(s,0,"missing renderer");
 /* A submission can reuse either draw list. Keep the published texture
    until a whole frame succeeds, and never preview a partial decode. */
 int pending=r->frame_state==LEFT_BUFFERED;
 r->frame_state=NO_PREVIEW;
 if(!f || !f->read || f->width<1 || f->height<1 || f->width>r->max_size || f->height>r->max_size ||
    f->source_width<1 || f->source_height<1 || f->aspect<0 || f->aspect>1 ||
    f->view<HD_VIEW_SINGLE || f->view>HD_VIEW_RIGHT || (f->view && (f->width&1)))
  return refuse(s,0,"invalid frame configuration");
 if(f->view==HD_VIEW_LEFT){
  if(!r->left){
   r->left=calloc(1,sizeof *r->left);
   if(!r->left || !allocate_view(r->left)){
    free(r->left);r->left=NULL;return refuse(s,0,"second camera allocation failed");
   }
  }
  r->left->art=r->art;
  if(!decode_view(r->left,f,s,&r->visits))return 0;
  r->left_serial=f->serial;
  r->left_source_width=f->source_width;r->left_source_height=f->source_height;
  r->frame_state=LEFT_BUFFERED;
  return HD_BUFFERED;
 }
 const struct presentation *left=NULL;
 if(f->view==HD_VIEW_RIGHT){
  if(!pending)return refuse(s,0,"missing first camera");
  left=&r->left->retained;
  if(r->left_serial!=f->serial || left->width!=f->width || left->height!=f->height ||
     r->left_source_width!=f->source_width || r->left_source_height!=f->source_height)
   return refuse(s,0,"mismatched camera pair");
 }
 if(!decode_view(&r->main,f,s,&r->visits))return 0;
 if(draw_frame(r,&r->main.retained,left,s,1-r->published,0)<0)return -1;
 r->published=1-r->published;
 r->frame_state=CAN_PREVIEW;
 return 1;
}
static struct presentation preview_frame(const struct view_data *view,int look,int mode){
 struct presentation f=view->retained;
 f.texture_mode=mode;
 f.details=fc_look_details(look);
 f.edge_hud=look&FC_LOOK_HUD;f.surface_shadows=look&FC_LOOK_SHADOW;
 f.smooth_textures=look&FC_LOOK_SMOOTH;f.antialias=look&FC_LOOK_AA;
 return f;
}
/* Draw into the inactive texture. Never execute another guest frame, read
   guest storage, or replace the published image for a menu comparison. */
unsigned hd_render_preview_mode(hd_render *r,int look,int mode,hd_stats *s){
 if(!s)return 0;
 memset(s,0,sizeof *s);
 if(!r || r->frame_state!=CAN_PREVIEW || (unsigned)mode>=FC_TEXTURE_COUNT)return 0;
 struct presentation f=preview_frame(&r->main,look,mode),left;
 if(f.view==HD_VIEW_RIGHT)left=preview_frame(r->left,look,mode);
 int dest=1-r->published;
 if(draw_frame(r,&f,f.view==HD_VIEW_RIGHT?&left:NULL,s,dest,1)<=0)return 0;
 return r->targets[dest];
}
unsigned hd_render_preview(hd_render *r,int look,int *msaa_unavailable){
 hd_stats s;
 unsigned image=hd_render_preview_mode(r,look,r?r->main.retained.texture_mode:0,&s);
 if(image && msaa_unavailable)*msaa_unavailable=r->ms_disabled;
 return image;
}
unsigned hd_render_texture(const hd_render *r){return r?r->targets[r->published]:0;}
static void reset_view(struct hd_gl *g,struct view_data *v){
 for(unsigned i=0;i<v->nt;i++){
  struct texture *t=&v->textures[i];
  if(t->index_gl)g->DeleteTextures(1,&t->index_gl);
  if(t->palette_gl)g->DeleteTextures(1,&t->palette_gl);
  free(t->index);free(t->colors);memset(t,0,sizeof *t);
 }
 v->nt=0;
}
void hd_render_reset(hd_render *r){
 if(!r)return;
 r->frame_state=NO_PREVIEW;
 for(unsigned i=0;i<ART_SHEETS;i++){
  struct art_page *a=&r->art[i];
  if(a->gl)r->gl.DeleteTextures(1,&a->gl);
  free(a->source);
  *a=(struct art_page){0};
 }
 reset_view(&r->gl,&r->main);
 if(r->left){
  reset_view(&r->gl,r->left);
  free(r->left->vertices);free(r->left->draws);free(r->left);r->left=NULL;
 }
}
void hd_render_shutdown(hd_render *r){
 if(!r)return;
 hd_render_reset(r);free_samples(r);
 struct hd_gl *g=&r->gl;
 for(int i=0;i<TARGET_COUNT;i++){
  if(r->targets[i])g->DeleteTextures(1,&r->targets[i]);
  if(r->fbos[i])g->DeleteFramebuffers(1,&r->fbos[i]);
 }
 if(r->vbo)g->DeleteBuffers(1,&r->vbo);
 if(r->vao)g->DeleteVertexArrays(1,&r->vao);
 for(int i=0;i<PROGRAM_COUNT;i++)if(r->programs[i].id)g->DeleteProgram(r->programs[i].id);
 free(r->main.vertices);free(r->main.draws);free(r);
}
