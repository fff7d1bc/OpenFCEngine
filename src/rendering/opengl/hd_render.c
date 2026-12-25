/* OpenGL consumer of owned camera snapshots. No simulation calls,
   guest reads, platform GL headers or implicit fallback. */
#include "hd_render.h"
#include "local_lights.h"
#include "appearance.h"
#include "texture_scale.h"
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

enum { ART_SHEETS=FC_TEXTURE_SHEETS, TEXTURE_UNITS=3 };
struct art_page {
    uint64_t serial;
    GLuint gl;
    int mode;
};
struct indexed_upload {
    GLuint indices,palette;
    uint64_t revision;
};

/* The world filter is a five-tap shader. Keep its extra sampling and the
   enlarged page lookup out of the default indexed program entirely. */
enum { PAGE_DETAIL=1, SOFT_FILTER=2, MATERIAL_DETAILS=4, PROGRAM_COUNT=8 };
struct hd_program {
 GLuint id;
 GLint shadow_u,casters_u,detail_u,art_u,viewport_u,shade_u,alpha_u,hud_u;
 GLint surface_u,lighting_u,lamps_u,panels_u,cover_u,midtones_u;
 unsigned primed;
 int failed;
};
enum { TARGET_COUNT=2 };
struct hd_render {
 struct hd_gl gl;GLuint vao,vbo,targets[TARGET_COUNT],fbos[TARGET_COUNT];
 int published,target_w[TARGET_COUNT],target_h[TARGET_COUNT],max_size;
 GLuint standby[TEXTURE_UNITS];
 struct hd_program programs[PROGRAM_COUNT];
 hd_enlarge enlarge;
 struct art_page art[ART_SHEETS];
 GLuint ms_fbo,ms_color;int ms_w,ms_h,ms_disabled;
 hd_scene *scene;
 const hd_camera *main,*left;
 struct indexed_upload pages[HD_MAX_TEXTURES],left_pages[HD_MAX_TEXTURES];
 struct art_page split_art[ART_SHEETS];
};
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
 "uniform usampler2D indices;uniform usampler2D palette;uniform int shade;uniform float alpha,midtones;"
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
 "\n#ifdef MATERIAL_DETAILS\n"
 "float transmission(vec3 src,vec3 ray,int lamp){"
 "int bits=int(cover[lamp/4][lamp%4]);float blocked=0.0;"
 "for(int i=0;bits!=0&&i<20;++i,bits>>=1){"
 "if((bits&1)==0)continue;vec4 wall=panels[i];bool fixedX=wall.x>0.0;"
 "float dist=abs(wall.x)-1.0-(fixedX?src.x:src.z);"
 "float travel=fixedX?ray.x:ray.z;if(abs(travel)<1.0)continue;"
 "float t=dist/travel;if(t<=0.0||t>=1.0||abs(travel-dist)<0.5)continue;vec3 hit=src+t*ray;"
 "float along=(fixedX?hit.z:hit.x)-wall.y;float width=max(0.5,(1.0-t)*1024.0);"
 "float u=min(along,8192.0-along);float v=min(hit.y-wall.z,wall.w-hit.y);"
 "float area=smoothstep(-width,width,u)*smoothstep(-width,width,v);"
 "blocked+=smoothstep(32.0,384.0,abs(dist))*area;if(blocked>=1.0)return 0.0;}"
 "return 1.0-blocked;}\n#endif\n"
 "void main(){vec3 c=rgb;float a=alpha;"
 "if(shade!=0){ivec2 tc=ivec2(floor(uv))&ivec2(255);uint ix=texelFetch(indices,tc,0).r;if(ix==0u)discard;"
 /* HD_MASKED_ADD shares the receiver's cutouts, never its color. */
 "if(shade==6){out_color=vec4(clamp(c,0,1),a);return;}"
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
 "bool unit=(light_mask&32768)!=0;int mask=light_mask&4095;"
 "if((local_lights&(unit?2:1))!=0 && mask!=0 && pos.w>0.0){"
 "vec3 world=pos.xyz/pos.w;vec3 light=vec3(0);"
 "for(int k=0;mask!=0 && k<24;k+=2,mask>>=1){"
 "if((mask&1)==0)continue;vec4 src=lamps[k];vec3 d=world-src.xyz;"
 "float v=max(0.0,1.0-dot(d,d)*src.w);float gain=unit?lamps[k+1].w:1.0;"
 "if((local_lights&4)!=0&&v>0.0)gain*=transmission(src.xyz,d,k/2);"
 "light+=lamps[k+1].rgb*(v*v)*gain;}"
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
 "if((surface_flags&1)!=0&&shade==0&&pos.w<0.0&&pos.w>-1.5)c*=smoothstep(0.0,1.0,max(pos.x,-4.0*pos.x));\n"
 "if((surface_flags&2)!=0&&pos.w< -1.5)c*=1.0+(pos.w+2.0)*(1.0-smoothstep(0.0,1.0,max(max(pos.x,pos.y),pos.z)));\n"
 "#endif\n"
 "if(midtones!=0.0){c=clamp(c,0.0,1.0);c+=midtones*c*(1.0-c);}"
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
 /* All programs can adjust midtones, including the indexed fallback. */
 return (mode?PAGE_DETAIL:0)|(smooth?SOFT_FILTER:0)|((details&~FC_LOOK_BRIGHTNESS)?MATERIAL_DETAILS:0);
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
  flags&MATERIAL_DETAILS?"\n#define MATERIAL_DETAILS\nuniform int surface_flags,local_lights;"
                         "uniform vec4 lamps[24],panels[20],cover[3];flat in int light_mask;\n":"",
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
 p->art_u=g->GetUniformLocation(p->id,"art");
 g->Uniform1i(p->art_u,2);
 p->detail_u=g->GetUniformLocation(p->id,"detail");
 p->surface_u=g->GetUniformLocation(p->id,"surface_flags");
 p->lighting_u=g->GetUniformLocation(p->id,"local_lights");
 p->lamps_u=g->GetUniformLocation(p->id,"lamps[0]");
 p->panels_u=g->GetUniformLocation(p->id,"panels[0]");
 p->cover_u=g->GetUniformLocation(p->id,"cover[0]");
 p->shadow_u=g->GetUniformLocation(p->id,"cast_shadows");
 p->casters_u=g->GetUniformLocation(p->id,"casters[0]");
 p->hud_u=g->GetUniformLocation(p->id,"hud_offset");
 p->viewport_u=g->GetUniformLocation(p->id,"viewport");
 p->shade_u=g->GetUniformLocation(p->id,"shade");
 p->alpha_u=g->GetUniformLocation(p->id,"alpha");
 p->midtones_u=g->GetUniformLocation(p->id,"midtones");
 return p;
}
static void tex_parameters(struct hd_gl *g){
 g->TexParameteri(G_TEXTURE_2D,G_MIN_FILTER,G_NEAREST);
 g->TexParameteri(G_TEXTURE_2D,G_MAG_FILTER,G_NEAREST);
 g->TexParameteri(G_TEXTURE_2D,G_WRAP_S,G_CLAMP);
 g->TexParameteri(G_TEXTURE_2D,G_WRAP_T,G_CLAMP);
}
/* Keep the warm-up images for solid-only cameras and missing optional art.
   Drivers can validate every active usampler even when shade or detail is
   zero. Mesa also specializes by format and power-of-two dimensions. */
static int create_standby(hd_render *r){
 struct hd_gl *g=&r->gl;
 g->ActiveTexture(G_TEXTURE0);
 g->GenTextures(TEXTURE_UNITS,r->standby);
 for(int i=0;i<TEXTURE_UNITS;i++){
  if(!r->standby[i])return 0;
  g->BindTexture(G_TEXTURE_2D,r->standby[i]);
  tex_parameters(g);
  int height=i==2?3:4; /* Only enlarged art has appended source rows. */
  g->TexImage2D(G_TEXTURE_2D,0,i?G_R16UI:G_R8UI,4,height,0,G_RED_INTEGER,i?G_UNSIGNED_SHORT:G_UNSIGNED_BYTE,NULL);
 }
 return !g->GetError();
}
static void bind_indexed(hd_render *r,const struct indexed_upload *page){
 struct hd_gl *g=&r->gl;
 g->ActiveTexture(G_TEXTURE0);g->BindTexture(G_TEXTURE_2D,page?page->indices:r->standby[0]);
 g->ActiveTexture(G_TEXTURE0+1);g->BindTexture(G_TEXTURE_2D,page?page->palette:r->standby[1]);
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
 if(!create_standby(r)){
  if(error&&n)snprintf(error,n,"cannot allocate integer sampler textures");
  restore_state(g,&state);hd_render_shutdown(r);return NULL;
 }
 g->GenVertexArrays(1,&r->vao);g->GenBuffers(1,&r->vbo);g->BindVertexArray(r->vao);g->BindBuffer(G_ARRAY_BUFFER,r->vbo);
 for(unsigned i=0;i<4;i++){int sizes[]={2,2,3,1};size_t offsets[]={0,2,4,7};g->EnableVertexAttribArray(i);g->VertexAttribPointer(i,sizes[i],G_FLOAT,0,sizeof(hd_vertex),(void*)(offsets[i]*sizeof(float)));}
 g->EnableVertexAttribArray(4);g->VertexAttribPointer(4,4,G_FLOAT,0,sizeof(hd_vertex),(void*)offsetof(hd_vertex,shadow.surface));
 g->EnableVertexAttribArray(5);g->VertexAttribPointer(5,4,G_UNSIGNED_BYTE,0,sizeof(hd_vertex),(void*)offsetof(hd_vertex,shadow.ids));
 g->EnableVertexAttribArray(6);g->VertexAttribPointer(6,4,G_UNSIGNED_BYTE,0,sizeof(hd_vertex),(void*)offsetof(hd_vertex,bounds));
 g->EnableVertexAttribArray(7);g->VertexAttribPointer(7,1,G_UNSIGNED_SHORT,0,sizeof(hd_vertex),(void*)offsetof(hd_vertex,lights));
 restore_state(g,&state);
 r->scene=hd_scene_create(r->max_size);
 if(!r->scene){if(error&&n)snprintf(error,n,"renderer storage allocation failed");hd_render_shutdown(r);return NULL;}
 return r;
}
void hd_render_set_enlarger(hd_render *r,hd_enlarge enlarge){
 if(r)r->enlarge=enlarge;
}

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
 /* A large photo may exceed the available memory even when the live
    game can use MSAA. Only remember a failure for that target size. */
 if(r->ms_disabled && r->ms_w==w && r->ms_h==h)return 0;
 r->ms_disabled=0;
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
 r->ms_w=w;r->ms_h=h;r->ms_disabled=1;
 fprintf(stderr,"HD polygon smoothing unavailable, continuing without MSAA\n");
 return 0;
}
/* Generate once per source generation and requested mode, never per draw.
   The unchanged PC page follows the enlarged square so a boundary
   sample never needs to borrow a pixel from an adjacent atlas cell.
   Both local cameras can use this upload. Original needs no extra image. */
static void prepare_art(hd_render *r,struct art_page *a,int mode,hd_stats *s,
                        const fc_texture_page *page){
 if(a->serial!=page->serial){
  a->serial=page->serial;
  a->mode=FC_TEXTURE_ORIGINAL;
 }
 unsigned scale=fc_texture_scale(mode);
 if(!scale || a->mode==mode || a->mode==-mode)return;
 struct hd_gl *g=&r->gl;
 unsigned width=256*scale,height=width+(scale>1?256/scale:0);
 unsigned bytes=width*height*sizeof(uint16_t);
 a->mode=-mode; /* A failed optional allocation must not retry every frame. */
 if(height>(unsigned)r->max_size){s->art_failures++;return;}
 const uint16_t *image=page->source;
 uint16_t *large=NULL;
 if(scale>1){
  large=malloc(bytes);
  if(!large){s->art_failures++;return;}
  if(r->enlarge)r->enlarge(large,page->source,page->indices,page->neutral,mode);
  else fc_art_enlarge(large,page->source,page->indices,page->neutral,mode);
  memcpy(large+width*width,page->source,FC_PAGE_PIXELS*sizeof *image);
  image=large;
 }
 if(!a->gl)g->GenTextures(1,&a->gl);
 g->ActiveTexture(G_TEXTURE0+2);
 g->BindTexture(G_TEXTURE_2D,a->gl);
 tex_parameters(g);
 g->TexImage2D(G_TEXTURE_2D,0,G_R16UI,(int)width,(int)height,0,G_RED_INTEGER,G_UNSIGNED_SHORT,image);
 free(large);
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
  if(!page->source || !page->indices || !page->neutral){
   s->art_failures++;
   continue;
  }
  prepare_art(r,&r->art[i],mode,s,page);
 }
 restore_state(g,&state);
}

/* Both eyes normally share the one enlarged sheet. Only a held split
   with two generations of the same sheet needs a second upload. */
static int different_sheet(const hd_camera *other,const hd_texture *page){
 for(unsigned i=0;i<other->texture_count;i++){
  const hd_texture *t=&other->textures[i];
  if(t->in_world && t->serial && t->sheet==page->sheet && t->serial!=page->serial)return 1;
 }
 return 0;
}
static void prepare_view_art(hd_render *r,const hd_camera *v,int mode,hd_stats *s){
 if(!mode)return;
 for(unsigned i=0;i<v->texture_count;i++){
  const hd_texture *t=&v->textures[i];
  if(!t->in_world || !t->original)continue;
  const fc_texture_page page={t->serial,t->original,t->indices,(const uint8_t *)(t->palette+32*256)};
  int separate=v==r->left && different_sheet(r->main,t);
  struct art_page *cache=separate?r->split_art:r->art;
  prepare_art(r,cache+t->sheet,mode,s,&page);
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
 GLuint fbo=0,color=0;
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
 for(int i=0;i<TEXTURE_UNITS;i++)g->BindSampler(i,0);
 bind_indexed(r,NULL);
 g->ActiveTexture(G_TEXTURE0+2);g->BindTexture(G_TEXTURE_2D,r->standby[enlarged?2:1]);
 hd_vertex tri[3]={{.x=0,.y=0},{.x=3,.y=0},{.x=0,.y=3}};
 g->BindVertexArray(r->vao);g->BindBuffer(G_ARRAY_BUFFER,r->vbo);
 g->BufferData(G_ARRAY_BUFFER,sizeof tri,tri,G_STREAM_DRAW);
 g->UseProgram(p->id);
 g->Uniform2f(p->viewport_u,1,1);g->Uniform1f(p->hud_u,0);
 g->Uniform1i(p->shade_u,HD_SOLID);g->Uniform1i(p->shadow_u,0);
 g->Uniform1f(p->alpha_u,1);
 g->Uniform1f(p->midtones_u,0);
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
 unsigned flags=program_flags(mode,look&FC_LOOK_SMOOTH,fc_look_render(look));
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

static const struct art_page *prepared_art(const hd_render *r,const hd_texture *t,int mode){
 /* A replay frame keeps the identity of the prepared sheet. It does
    not need a second copy of the source pixels used to enlarge it. */
 if(!t->serial)return NULL;
 const struct art_page *a=&r->art[t->sheet];
 if(a->serial==t->serial && a->mode==mode && a->gl)return a;
 a=&r->split_art[t->sheet];
 return a->serial==t->serial && a->mode==mode && a->gl?a:NULL;
}

/* A refused frame or pending left camera may have refreshed the CPU
   page without drawing it. Compare against what reached this context. */
static void upload_pages(struct hd_gl *g,struct indexed_upload *pages,
                         const hd_camera *v,hd_stats *s){
 for(unsigned i=0;i<v->texture_count;i++){
  const hd_texture *t=&v->textures[i];
  struct indexed_upload *page=pages+t->slot;
  s->textures++;
  if(page->revision==t->revision)continue;
  if(!page->indices)g->GenTextures(1,&page->indices);
  if(!page->palette)g->GenTextures(1,&page->palette);
  g->ActiveTexture(G_TEXTURE0);
  g->BindTexture(G_TEXTURE_2D,page->indices);
  tex_parameters(g);
  g->TexImage2D(G_TEXTURE_2D,0,G_R8UI,256,256,0,G_RED_INTEGER,G_UNSIGNED_BYTE,t->indices);
  g->ActiveTexture(G_TEXTURE0+1);
  g->BindTexture(G_TEXTURE_2D,page->palette);
  tex_parameters(g);
  g->TexImage2D(G_TEXTURE_2D,0,G_R16UI,256,t->rows,0,G_RED_INTEGER,G_UNSIGNED_SHORT,t->palette);
  page->revision=t->revision;
  s->uploads++;
 }
}
static void draw_view(hd_render *r,const hd_camera *v,const hd_presentation *f,hd_stats *s,GLuint resolve){
 struct hd_gl *g=&r->gl;
 struct hd_program *p=program_for(r,program_flags(f->texture_mode,f->smooth_textures,f->details),NULL,0);
 if(!p){
  s->missing_details|=f->details&~FC_LOOK_BRIGHTNESS;
  p=program_for(r,program_flags(f->texture_mode,f->smooth_textures,0),NULL,0);
  if(!p)p=&r->programs[0];
  s->art_failures++;
 }
 int width=hd_view_width(f),x=f->view==HD_VIEW_RIGHT?width:0;
 int sw=width,sh=f->height;
 g->Viewport(x,0,width,f->height);
 /* A primitive can straddle the local camera frustum. Never let it
    overwrite the other player, including the fitted tactical map. */
 if(f->view || f->aspect==HD_ASPECT_FIT){
  if(f->aspect==HD_ASPECT_FIT){
   float scale=hd_view_scale(f);
   sw=(int)lroundf(hd_source_extent(f)*scale);sh=(int)lroundf(1920*scale);
  }
  g->Enable(G_SCISSOR);g->Scissor(x+(width-sw)/2,(f->height-sh)/2,sw,sh);
 }
 int cover=resolve && g->IsEnabled(G_MULTISAMPLE);
 g->UseProgram(p->id);g->Uniform2f(p->viewport_u,(float)width,(float)f->height);g->BindVertexArray(r->vao);g->BindBuffer(G_ARRAY_BUFFER,r->vbo);g->BufferData(G_ARRAY_BUFFER,v->vertex_count*sizeof *v->vertices,v->vertices,G_STREAM_DRAW);
 struct indexed_upload *pages=v==r->left?r->left_pages:r->pages;
 upload_pages(g,pages,v,s);
 /* Shift complete HUD groups by the exact added margin, leaving all decoded
    positions intact for the opposite presentation of the same frame. */
 float margin=fmaxf(0,(3*f->width-4*f->height)/(f->view?12.0f:6.0f));
 int casting=f->surface_shadows && v->caster_count;
 g->Uniform1i(p->shadow_u,casting);
 if(p->surface_u>=0){
  int glow=(f->details&FC_LOOK_GLOW)!=0;
  g->Uniform1i(p->surface_u,fc_surface_options(f->details));
  if(glow)s->soft_glows+=v->soft_glows;
 }
 if(p->lighting_u>=0){
  int lighting=v->lamp_count?fc_light_options(f->details,v->walls!=NULL):0;
  g->Uniform1i(p->lighting_u,lighting);
  if(lighting){
   g->Uniform4fv(p->lamps_u,2*v->lamp_count,v->lamps[0]);
   if(lighting&4){
    g->Uniform4fv(p->panels_u,HD_WALL_LIMIT,v->walls->panels[0]);
    g->Uniform4fv(p->cover_u,3,v->walls->masks[0]);
   }
   s->light_sources+=v->lamp_count;
   s->lit_faces+=hd_lit_faces(v,lighting);
  }
 }
 if(casting)g->Uniform4fv(p->casters_u,2*v->caster_count,v->casters[0]);
 /* Keep the same sampler formats as the prepared draw even when this
    view starts with an untextured effect. Every binding cache is local
    to this camera. Never reorder packets to group them by material. */
 int last_hud=3,last_detail=-1,last_shade=-1,last_blend=-1;
 float last_alpha=-1,last_midtones=-1;
 const hd_texture *last_texture=v->texture_count?v->textures:NULL;
 bind_indexed(r,last_texture?pages+last_texture->slot:NULL);
 GLuint last_art=0;
 if(p->art_u>=0){
  last_art=r->standby[fc_texture_scale(f->texture_mode)>1?2:1];
  for(int i=0;i<ART_SHEETS;i++){
   if(r->art[i].mode!=f->texture_mode || !r->art[i].gl)continue;
   last_art=r->art[i].gl;
   break;
  }
  g->ActiveTexture(G_TEXTURE0+2);g->BindTexture(G_TEXTURE_2D,last_art);
 }
 /* Switching off multisampling on a multisampled target can leave
    some samples of an earlier world edge visible through blended
    glyphs. Resolve this camera once, just after its last polygon.
    Keep interleaved commands in place and the final HUD pixel sharp. */
 unsigned end=v->draw_count;
 if(resolve){
  if(!f->antialias)end=0;
  while(end && !hd_camera_draw(v,end-1)->polygon)end--;
 }
 for(unsigned i=0;i<=v->draw_count;i++){
  if(resolve && i==end){
   g->Disable(G_SCISSOR);
   g->BindFramebuffer(G_READ_FRAMEBUFFER,r->ms_fbo);
   g->BindFramebuffer(G_DRAW_FRAMEBUFFER,resolve);
   g->BlitFramebuffer(x,0,x+width,f->height,x,0,x+width,f->height,G_COLOR_BUFFER_BIT,G_NEAREST);
   if(f->view || f->aspect==HD_ASPECT_FIT)g->Enable(G_SCISSOR);
  }
  if(i==v->draw_count)break;
  const hd_draw *d=hd_camera_draw(v,i);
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
   const hd_texture *t=&v->textures[d->tex];
   const struct art_page *art=prepared_art(r,t,f->texture_mode);
   if(art){
    if(last_art!=art->gl){
     g->ActiveTexture(G_TEXTURE0+2);
     g->BindTexture(G_TEXTURE_2D,art->gl);
     last_art=art->gl;
    }
    detail=(int)fc_texture_scale(art->mode);
    s->art_draws++;
   }else if(t->original)s->art_deferred++;
  }
  if(detail!=last_detail){g->Uniform1i(p->detail_u,detail);last_detail=detail;}
  if(d->shade && last_texture!=&v->textures[d->tex]){
   last_texture=&v->textures[d->tex];
   bind_indexed(r,pages+last_texture->slot);
  }
  if(d->alpha!=last_alpha){g->Uniform1f(p->alpha_u,d->alpha);last_alpha=d->alpha;}
  float midtones=d->world_texture?fc_midtone_gain(f->details):0;
  if(midtones!=last_midtones){g->Uniform1f(p->midtones_u,midtones);last_midtones=midtones;}
  if(last_blend!=d->blend){set_blend(g,d->blend);last_blend=d->blend;}
  g->DrawArrays(G_TRIANGLES,d->first,d->count);
 }
}
static int draw_frame(hd_render *r,const hd_presentation *f,const hd_presentation *left,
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
  prepare_view_art(r,r->main,f->texture_mode,s);
 }
 GLuint resolve=aa?r->fbos[dest]:0;
 if(left){
  draw_view(r,r->left,left,s,resolve);
  if(aa)g->BindFramebuffer(G_DRAW_FRAMEBUFFER,r->ms_fbo);
 }
 draw_view(r,r->main,f,s,resolve);
 if(aa){
  if(prior)g->Enable(G_MULTISAMPLE);else g->Disable(G_MULTISAMPLE);
  g->Disable(G_SCISSOR);
 }
 GLenum err=g->GetError();restore_state(g,&state);
 if(err){
  /* A failed required upload must be retried on the next submission. */
  for(unsigned i=0;i<HD_MAX_TEXTURES;i++)r->pages[i].revision=r->left_pages[i].revision=0;
  snprintf(s->reason,sizeof s->reason,"OpenGL error %04x",err);
  return -1;
 }
 return 1;
}

int hd_render_frame(hd_render *r,const hd_frame *f,hd_stats *s){
 hd_stats local;
 if(!s)s=&local;
 if(!r){
  memset(s,0,sizeof *s);
  return refuse(s,0,"missing renderer");
 }
 /* A new submission ends the previous preview. Keep the published
    image until an entire new scene has been decoded and drawn. */
 r->main=r->left=NULL;
 int result=hd_scene_decode(r->scene,f,s);
 if(result!=1)return result;
 r->main=hd_scene_camera(r->scene,f->view);
 r->left=hd_scene_camera(r->scene,HD_VIEW_LEFT);
 const hd_presentation *left=r->left?&r->left->presentation:NULL;
 if(draw_frame(r,&r->main->presentation,left,s,1-r->published,0)<0){
  r->main=r->left=NULL;
  return -1;
 }
 r->published=1-r->published;
 return 1;
}

hd_scene *hd_render_decoded(hd_render *r){return r->scene;}
int hd_render_image_size(const hd_render *r,unsigned image,int *w,int *h){
 if(image)for(int i=0;i<TARGET_COUNT;i++)if(r->targets[i]==image){
  *w=r->target_w[i];*h=r->target_h[i];
  return 1;
 }
 return 0;
}
unsigned hd_render_redraw(hd_render *r,const hd_camera *main,const hd_camera *left,hd_stats *preview){
 const hd_camera *current=r->main,*other=r->left;
 int dest=1-r->published;
 hd_stats local,*stats=preview?preview:&local;
 *stats=(hd_stats){0};
 r->main=main;
 r->left=left;
 int ok=draw_frame(r,&main->presentation,left?&left->presentation:NULL,stats,dest,preview!=NULL);
 r->main=current;
 r->left=other;
 return ok>0?r->targets[dest]:0;
}

/* Draw into the inactive texture. Never execute another guest frame, read
   guest storage, or replace the published image for a menu comparison. */
unsigned hd_render_preview_mode(hd_render *r,int look,int mode,hd_stats *s){
 if(!s)return 0;
 memset(s,0,sizeof *s);
 if(!r || !r->main || (unsigned)mode>=FC_TEXTURE_COUNT)return 0;
 hd_presentation f=hd_preview_style(r->main,look,mode),left;
 if(f.view==HD_VIEW_RIGHT)left=hd_preview_style(r->left,look,mode);
 int dest=1-r->published;
 if(draw_frame(r,&f,f.view==HD_VIEW_RIGHT?&left:NULL,s,dest,1)<=0)return 0;
 return r->targets[dest];
}
unsigned hd_render_preview(hd_render *r,int look,int *msaa_unavailable){
 hd_stats s;
 unsigned image=hd_render_preview_mode(r,look,r && r->main?r->main->presentation.texture_mode:0,&s);
 if(image && msaa_unavailable)*msaa_unavailable=r->ms_disabled;
 return image;
}
unsigned hd_render_texture(const hd_render *r){return r?r->targets[r->published]:0;}

static void reset_pages(struct hd_gl *g,struct indexed_upload *pages,struct art_page *art){
 for(unsigned i=0;i<HD_MAX_TEXTURES;i++){
  struct indexed_upload *page=pages+i;
  if(page->indices)g->DeleteTextures(1,&page->indices);
  if(page->palette)g->DeleteTextures(1,&page->palette);
  *page=(struct indexed_upload){0};
 }
 for(unsigned i=0;i<ART_SHEETS;i++){
  if(art[i].gl)g->DeleteTextures(1,&art[i].gl);
  art[i]=(struct art_page){0};
 }
}

void hd_render_reset(hd_render *r){
 if(!r)return;
 r->main=r->left=NULL;
 reset_pages(&r->gl,r->pages,r->art);
 reset_pages(&r->gl,r->left_pages,r->split_art);
 hd_scene_reset(r->scene);
}

void hd_render_drop_targets(hd_render *r){
 free_samples(r);
 r->ms_disabled=0;
 struct hd_gl *g=&r->gl;
 for(int i=0;i<TARGET_COUNT;i++){
  if(r->targets[i])g->DeleteTextures(1,&r->targets[i]);
  if(r->fbos[i])g->DeleteFramebuffers(1,&r->fbos[i]);
  r->targets[i]=r->fbos[i]=0;
  r->target_w[i]=r->target_h[i]=0;
 }
}

void hd_render_abandon(hd_render *r){
 if(!r)return;
 hd_scene_destroy(r->scene);
 free(r);
}
void hd_render_shutdown(hd_render *r){
 if(!r)return;
 hd_render_reset(r);
 hd_render_drop_targets(r);
 struct hd_gl *g=&r->gl;
 g->DeleteTextures(TEXTURE_UNITS,r->standby);
 if(r->vbo)g->DeleteBuffers(1,&r->vbo);
 if(r->vao)g->DeleteVertexArrays(1,&r->vao);
 for(int i=0;i<PROGRAM_COUNT;i++)if(r->programs[i].id)g->DeleteProgram(r->programs[i].id);
 hd_render_abandon(r);
}
