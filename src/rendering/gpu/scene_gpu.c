/* Draw the same decoded camera snapshots as OpenGL. SDL's renderer owns
   the window and GPU device. This file owns the scene resources. */
#include "scene_gpu.h"
#include "gpu_program.h"
#include "rendering/opengl/appearance.h"
#include "rendering/opengl/local_lights.h"
#include "rendering/opengl/texture_cache.h"
#include "gpu_shaders.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COLOR SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM
enum { BLENDS=HD_SUBTRACT+1 };
typedef struct {
    SDL_Texture *wrapper;
    SDL_GPUTexture *color;
    int w,h;
} picture;
typedef struct {
    SDL_GPUTexture *indices,*palette;
    unsigned rows;
    uint64_t revision;
} indexed_page;
typedef struct {
    SDL_GPUTexture *texture;
    uint64_t serial;
    int mode;
} art_page;
typedef struct {
    const hd_camera *camera;
    hd_presentation format;
    indexed_page pages[HD_MAX_TEXTURES];
    SDL_GPUBuffer *vertices;
    unsigned capacity,resolve_at;
} view_state;

struct fc_gpu_scene {
    SDL_Renderer *renderer;
    SDL_GPUDevice *device;
    SDL_GPUFence *last_scene;
    SDL_GPUPresentMode mode,play_mode,menu_mode;
    bool manage_mode,playing,restore_vertices;
    hd_scene *scene;
    SDL_GPUGraphicsPipeline *pipeline[2][BLENDS];
    SDL_GPUTexture *dummy,*samples;
    int sample_width,sample_height;
    picture targets[2];
    unsigned published;
    view_state main,left;
    art_page art[FC_TEXTURE_SHEETS],split_art[FC_TEXTURE_SHEETS];
    unsigned frames,reads,previews,aa_frames;
    Uint64 draws,packets,interleaved;
};

/* The input record belongs to the decoder. Keep the shader layout and
   the two uniform blocks explicit and fail the build if they drift. */
typedef struct { float width,height,offset,pad; } view_params;
typedef struct {
    int shade;
    float alpha;
    int detail,filter_world,shadows,lights,surface_flags;
    float midtones;
} draw_params;
typedef struct {
    float casters[FC_SHADOW_MAX][8],lamps[FC_LIGHT_LIMIT][8];
    hd_light_walls walls;
} light_params;
_Static_assert(sizeof(draw_params)==32 && sizeof(view_params)==16,"GPU uniforms");
_Static_assert(FC_SHADOW_MAX==96 && FC_LIGHT_LIMIT==12 && sizeof(light_params)==239*16,
               "GPU lighting block");
_Static_assert(offsetof(hd_vertex,lights)+4<=sizeof(hd_vertex),"USHORT2 needs tail padding");

static SDL_GPUGraphicsPipeline *make_pipeline(SDL_GPUDevice *d,SDL_GPUShader *vs,
                                               SDL_GPUShader *fs,int blend,bool aa){
    const SDL_GPUVertexBufferDescription layout={.pitch=sizeof(hd_vertex)};
    const SDL_GPUVertexAttribute attrs[]={
        {0,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,offsetof(hd_vertex,x)},
        {1,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,offsetof(hd_vertex,u)},
        {2,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,offsetof(hd_vertex,r)},
        {3,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT,offsetof(hd_vertex,row)},
        {4,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,offsetof(hd_vertex,shadow.surface)},
        {5,0,SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4,offsetof(hd_vertex,shadow.ids)},
        {6,0,SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4,offsetof(hd_vertex,bounds)},
        {7,0,SDL_GPU_VERTEXELEMENTFORMAT_USHORT2,offsetof(hd_vertex,lights)}
    };
    SDL_GPUColorTargetDescription out={.format=COLOR,.blend_state={
        .enable_blend=blend!=HD_OPAQUE,
        .color_blend_op=blend==HD_SUBTRACT?SDL_GPU_BLENDOP_REVERSE_SUBTRACT:SDL_GPU_BLENDOP_ADD,
        .src_color_blendfactor=blend==HD_OVER?SDL_GPU_BLENDFACTOR_SRC_ALPHA:SDL_GPU_BLENDFACTOR_ONE,
        .dst_color_blendfactor=blend==HD_OVER?SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA:SDL_GPU_BLENDFACTOR_ONE,
        .alpha_blend_op=SDL_GPU_BLENDOP_ADD,
        .src_alpha_blendfactor=SDL_GPU_BLENDFACTOR_ZERO,.dst_alpha_blendfactor=SDL_GPU_BLENDFACTOR_ONE
    }};
    SDL_GPUGraphicsPipelineCreateInfo info={
        .vertex_shader=vs,.fragment_shader=fs,
        .vertex_input_state={.vertex_buffer_descriptions=&layout,.num_vertex_buffers=1,
            .vertex_attributes=attrs,.num_vertex_attributes=SDL_arraysize(attrs)},
        .primitive_type=SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
        .rasterizer_state={.enable_depth_clip=true},
        .multisample_state={.sample_count=aa?SDL_GPU_SAMPLECOUNT_4:SDL_GPU_SAMPLECOUNT_1},
        .target_info={.color_target_descriptions=&out,.num_color_targets=1}
    };
    return SDL_CreateGPUGraphicsPipeline(d,&info);
}

FcGpuProgram fc_gpu_embedded_program(void){
    return fc_gpu_program(FC_GPU_EMBEDDED_MSL);
}

/* A backend may log its compiler error without setting SDL_GetError().
   Keep the failing stage and preserve the diagnostic across teardown. */
static void failure(char *message,size_t size,const char *step){
    const char *why=SDL_GetError();
    snprintf(message,size,"%s %s failed: %s",fc_gpu_embedded_program().language,
             step,*why?why:"see SDL driver log");
}

static bool pipelines(fc_gpu_scene *r,char *error,size_t size){
    SDL_GPUDevice *d=r->device;
    FcGpuProgram p=fc_gpu_embedded_program();
    SDL_GPUShaderCreateInfo vert=fc_gpu_shader(p,SDL_GPU_SHADERSTAGE_VERTEX,
        fc_gpu_vertex_code,sizeof fc_gpu_vertex_code);
    SDL_GPUShaderCreateInfo frag=fc_gpu_shader(p,SDL_GPU_SHADERSTAGE_FRAGMENT,
        fc_gpu_fragment_code,sizeof fc_gpu_fragment_code);
    SDL_ClearError();
    SDL_GPUShader *vs=SDL_CreateGPUShader(d,&vert);
    if(!vs){failure(error,size,"vertex shader");return false;}
    SDL_ClearError();
    SDL_GPUShader *fs=SDL_CreateGPUShader(d,&frag);
    bool ok=fs!=NULL;
    if(!fs)failure(error,size,"fragment shader");
    /* Create the complete state set before any gameplay. Never make a
       pipeline in response to a new particle or blend in a live frame. */
    for(int aa=0;ok && aa<2;aa++){
        if(aa && !SDL_GPUTextureSupportsSampleCount(d,COLOR,SDL_GPU_SAMPLECOUNT_4))break;
        for(int i=0;i<BLENDS;i++){
            SDL_ClearError();
            r->pipeline[aa][i]=make_pipeline(d,vs,fs,i,aa);
            if(!r->pipeline[aa][i]){
                char label[64];
                snprintf(label,sizeof label,"%sblend pipeline %d",aa?"4x MSAA ":"",i);
                failure(error,size,label);
                if(!aa)ok=false;
                else fprintf(stderr,"scene GPU MSAA unavailable: %s\n",error);
                break;
            }
        }
    }
    SDL_ReleaseGPUShader(d,vs);
    if(fs)SDL_ReleaseGPUShader(d,fs);
    return ok;
}

static SDL_GPUTexture *make_texture(fc_gpu_scene *r,SDL_GPUTextureFormat format,
                                     unsigned w,unsigned h,bool multisampled){
    SDL_GPUTextureCreateInfo info={
        .type=SDL_GPU_TEXTURETYPE_2D,.format=format,
        .usage=multisampled?SDL_GPU_TEXTUREUSAGE_COLOR_TARGET:SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ,
        .width=w,.height=h,.layer_count_or_depth=1,.num_levels=1,
        .sample_count=multisampled?SDL_GPU_SAMPLECOUNT_4:SDL_GPU_SAMPLECOUNT_1
    };
    return SDL_CreateGPUTexture(r->device,&info);
}
static void release_texture(fc_gpu_scene *r,SDL_GPUTexture **texture){
    if(*texture)SDL_ReleaseGPUTexture(r->device,*texture);
    *texture=NULL;
}
static void release_picture(picture *p){
    if(p->wrapper)SDL_DestroyTexture(p->wrapper);
    *p=(picture){0};
}
static bool resize_picture(fc_gpu_scene *r,picture *p,int w,int h){
    if(p->color && p->w==w && p->h==h)return true;
    SDL_Texture *wrapper=SDL_CreateTexture(r->renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_TARGET,w,h);
    if(!wrapper)return false;
    SDL_GPUTexture *color=SDL_GetPointerProperty(SDL_GetTextureProperties(wrapper),
                                                SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER,NULL);
    if(!color || !SDL_SetTextureBlendMode(wrapper,SDL_BLENDMODE_NONE) ||
       !SDL_SetTextureScaleMode(wrapper,SDL_SCALEMODE_LINEAR)){
        SDL_DestroyTexture(wrapper);
        return false;
    }
    release_picture(p);
    *p=(picture){wrapper,color,w,h};
    return true;
}
static bool use_samples(fc_gpu_scene *r,bool requested,int w,int h){
    if(!requested || r->sample_width!=w || r->sample_height!=h)release_texture(r,&r->samples);
    if(!requested || !r->pipeline[1][BLENDS-1])return false;
    if(!r->samples){
        if(r->sample_width==-w && r->sample_height==h)return false;
        r->samples=make_texture(r,COLOR,w,h,true);
        r->sample_width=r->samples?w:-w;
        r->sample_height=h;
        if(!r->samples)fprintf(stderr,"scene GPU cannot allocate MSAA: %s\n",SDL_GetError());
    }
    return r->samples!=NULL;
}

static SDL_GPUTransferBuffer *transfer(fc_gpu_scene *r,unsigned bytes,SDL_GPUTransferBufferUsage usage){
    SDL_GPUTransferBufferCreateInfo info={.usage=usage,.size=bytes};
    return SDL_CreateGPUTransferBuffer(r->device,&info);
}
/* Transfer storage is owned by the command buffer after recording.
   SDL defers destruction until the last command referencing it completes. */
static SDL_GPUTransferBuffer *copy_bytes(fc_gpu_scene *r,const void *src,unsigned bytes){
    SDL_GPUTransferBuffer *b=transfer(r,bytes,SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD);
    if(!b)return NULL;
    void *dst=SDL_MapGPUTransferBuffer(r->device,b,false);
    if(!dst){
        SDL_ReleaseGPUTransferBuffer(r->device,b);
        return NULL;
    }
    memcpy(dst,src,bytes);
    SDL_UnmapGPUTransferBuffer(r->device,b);
    return b;
}
static bool upload(fc_gpu_scene *r,SDL_GPUCopyPass *pass,SDL_GPUTexture *texture,
                   unsigned w,unsigned h,const void *pixels,unsigned bytes){
    SDL_GPUTransferBuffer *b=copy_bytes(r,pixels,bytes);
    if(!b)return false;
    SDL_GPUTextureTransferInfo src={.transfer_buffer=b};
    SDL_GPUTextureRegion dst={.texture=texture,.w=w,.h=h,.d=1};
    SDL_UploadToGPUTexture(pass,&src,&dst,true);
    SDL_ReleaseGPUTransferBuffer(r->device,b);
    return true;
}
static bool upload_view(fc_gpu_scene *r,SDL_GPUCopyPass *pass,view_state *view,hd_stats *s){
    const hd_camera *v=view->camera;
    unsigned bytes=v->vertex_count*sizeof(hd_vertex);
    if(bytes>view->capacity){
        unsigned capacity=(bytes+65535u)&~65535u;
        SDL_GPUBufferCreateInfo info={.usage=SDL_GPU_BUFFERUSAGE_VERTEX,.size=capacity};
        SDL_GPUBuffer *buffer=SDL_CreateGPUBuffer(r->device,&info);
        if(!buffer)return false;
        if(view->vertices)SDL_ReleaseGPUBuffer(r->device,view->vertices);
        view->vertices=buffer;
        view->capacity=capacity;
    }
    if(bytes){
        SDL_GPUTransferBuffer *b=copy_bytes(r,v->vertices,bytes);
        if(!b)return false;
        SDL_GPUTransferBufferLocation src={.transfer_buffer=b};
        SDL_GPUBufferRegion dst={.buffer=view->vertices,.size=bytes};
        SDL_UploadToGPUBuffer(pass,&src,&dst,true);
        SDL_ReleaseGPUTransferBuffer(r->device,b);
    }
    for(unsigned i=0;i<v->texture_count;i++){
        const hd_texture *t=v->textures+i;
        indexed_page *p=view->pages+t->slot;
        s->textures++;
        if(p->revision==t->revision && p->revision)continue;
        if(!p->indices)p->indices=make_texture(r,SDL_GPU_TEXTUREFORMAT_R8_UINT,256,256,false);
        if(p->rows!=t->rows)release_texture(r,&p->palette);
        p->rows=t->rows;
        if(!p->palette)p->palette=make_texture(r,SDL_GPU_TEXTUREFORMAT_R16_UINT,256,t->rows,false);
        if(!p->indices || !p->palette ||
           !upload(r,pass,p->indices,256,256,t->indices,FC_PAGE_PIXELS) ||
           !upload(r,pass,p->palette,256,t->rows,t->palette,256*t->rows*sizeof *t->palette))return false;
        p->revision=t->revision;
        s->uploads++;
    }
    return true;
}

/* Original colour is packed directly after the enlarged square. Border
   samples from another atlas cell fall back to that unscaled page.
   Only mission preparation and held comparisons may reconstruct a sheet. */
static void prepare_art(fc_gpu_scene *r,SDL_GPUCopyPass *pass,art_page *entry,
                        const fc_texture_page *page,int mode,hd_stats *s){
    if(!page->serial || (entry->serial==page->serial && entry->mode==mode))return;
    if(!page->source || !page->indices || !page->neutral){s->art_failures++;return;}
    unsigned scale=fc_texture_scale(mode);
    if(!scale)return;
    unsigned w=256*scale,h=w+(scale>1?256/scale:0);
    unsigned bytes=w*h*sizeof(uint16_t);
    const uint16_t *src=page->source;
    uint16_t *large=NULL;
    if(scale>1){
        large=malloc(bytes);
        if(!large){s->art_failures++;return;}
        fc_texture_cache_enlarge(large,src,page->indices,page->neutral,mode);
        memcpy(large+w*w,src,FC_PAGE_PIXELS*sizeof *src);
        src=large;
    }
    SDL_GPUTexture *art=make_texture(r,SDL_GPU_TEXTUREFORMAT_R16_UINT,w,h,false);
    bool ok=art && upload(r,pass,art,w,h,src,bytes);
    free(large);
    if(!ok){
        release_texture(r,&art);
        s->art_failures++;
        return;
    }
    release_texture(r,&entry->texture);
    *entry=(art_page){art,page->serial,mode};
    s->art_uploads++;
    s->art_bytes+=bytes;
}

static bool finish_scene(fc_gpu_scene *r){
    if(!r->last_scene)return true;
    bool ok=SDL_WaitForGPUFences(r->device,true,&r->last_scene,1);
    SDL_ReleaseGPUFence(r->device,r->last_scene);
    r->last_scene=NULL;
    return ok;
}

/* The copy calls above only record work. Never let a failed submission
   publish those serials as a cache hit on the next visit or comparison. */
static bool submit(fc_gpu_scene *r,SDL_GPUCommandBuffer *cmd,bool drawing){
    if(!drawing){
        if(SDL_SubmitGPUCommandBuffer(cmd))return true;
    }else{
        /* Presentation can skip several decoded frames in a fast replay.
           The swapchain does not throttle those offscreen commands. Let
           the CPU record the next scene concurrently, but keep only one
           outstanding when submitting it to the device. */
        if(finish_scene(r))r->last_scene=SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
        else SDL_CancelGPUCommandBuffer(cmd);
        if(r->last_scene)return true;
    }
    for(unsigned i=0;i<FC_TEXTURE_SHEETS;i++)
        r->art[i].serial=r->split_art[i].serial=0;
    for(unsigned i=0;i<HD_MAX_TEXTURES;i++)
        r->main.pages[i].revision=r->left.pages[i].revision=0;
    return false;
}
static void fc_gpu_prepare(void *state,int mode,const fc_texture_page *pages,hd_stats *s){
    fc_gpu_scene *r=state;
    *s=(hd_stats){0};
    if(!fc_texture_scale(mode))return;
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(r->device);
    if(!cmd){s->art_failures++;return;}
    SDL_GPUCopyPass *pass=SDL_BeginGPUCopyPass(cmd);
    for(int i=0;i<FC_TEXTURE_SHEETS;i++)prepare_art(r,pass,r->art+i,pages+i,mode,s);
    SDL_EndGPUCopyPass(pass);
    if(!submit(r,cmd,false))s->art_failures++;
}
static bool distinct_left_sheet(const hd_camera *right,const hd_texture *page){
    for(unsigned i=0;i<right->texture_count;i++){
        const hd_texture *other=right->textures+i;
        if(other->in_world && other->serial && other->sheet==page->sheet &&
           other->serial!=page->serial)return true;
    }
    return false;
}
static void prepare_preview(fc_gpu_scene *r,SDL_GPUCopyPass *pass,view_state *view,hd_stats *s){
    const hd_camera *v=view->camera;
    if(!view->format.texture_mode)return;
    for(unsigned i=0;i<v->texture_count;i++){
        const hd_texture *t=v->textures+i;
        if(!t->in_world || !t->original)continue;
        const fc_texture_page page={t->serial,t->original,t->indices,(const uint8_t *)(t->palette+32*256)};
        bool separate=view==&r->left && distinct_left_sheet(r->main.camera,t);
        art_page *cache=separate?r->split_art:r->art;
        prepare_art(r,pass,cache+t->sheet,&page,view->format.texture_mode,s);
    }
}
static SDL_GPUTexture *prepared_art(fc_gpu_scene *r,const hd_texture *t,int mode){
    if(!t->serial)return NULL;
    const art_page *entry=r->art+t->sheet;
    if(entry->serial==t->serial && entry->mode==mode)return entry->texture;
    entry=r->split_art+t->sheet;
    return entry->serial==t->serial && entry->mode==mode?entry->texture:NULL;
}

/* Packet order is part of blending and occlusion. Only merge adjacent
   runs where the vertex interval and all draw state already match. */
static bool contiguous(const hd_draw *d,const hd_draw *next,unsigned count){
    return next->first==d->first+count && d->shade==next->shade &&
        d->blend==next->blend && d->hud==next->hud && d->alpha==next->alpha &&
        d->world_texture==next->world_texture && (!d->shade || d->tex==next->tex);
}

static void draw_view(fc_gpu_scene *r,SDL_GPUCommandBuffer *cmd,SDL_GPURenderPass *pass,
                      const view_state *view,bool aa,hd_stats *s){
    const hd_camera *v=view->camera;
    const hd_presentation *f=&view->format;
    unsigned begin=aa?0:view->resolve_at,end=aa?view->resolve_at:v->draw_count;
    if(begin==end)return;
    int w=hd_view_width(f),h=f->height,x=f->view==HD_VIEW_RIGHT?w:0;
    SDL_GPUViewport viewport={(float)x,0,(float)w,(float)h,0,1};
    SDL_Rect full={x,0,w,h},clip=full;
    if(f->aspect==HD_ASPECT_FIT){
        float scale=hd_view_scale(f);
        clip.w=(int)lroundf(hd_source_extent(f)*scale);
        clip.h=(int)lroundf(1920*scale);
        clip.x=x+(w-clip.w)/2;
        clip.y=(h-clip.h)/2;
    }
    SDL_SetGPUViewport(pass,&viewport);
    SDL_GPUBufferBinding vb={.buffer=view->vertices};
    SDL_BindGPUVertexBuffers(pass,0,&vb,1);
    light_params effects={0};
    if(v->caster_count)memcpy(effects.casters,v->casters,v->caster_count*sizeof *v->casters);
    if(v->lamp_count)memcpy(effects.lamps,v->lamps,v->lamp_count*sizeof *v->lamps);
    if(v->walls && (f->details&FC_LOOK_BARRIERS))effects.walls=*v->walls;
    SDL_PushGPUFragmentUniformData(cmd,1,&effects,sizeof effects);
    float margin=fmaxf(0,(3*f->width-4*h)/(f->view?12.0f:6.0f));
    draw_params params={
        .filter_world=!!f->smooth_textures,.shadows=f->surface_shadows && v->caster_count,
        .lights=v->lamp_count?fc_light_options(f->details,v->walls!=NULL):0,
        .surface_flags=fc_surface_options(f->details)
    };
    /* Integer pages use samplerless loads. Binding a filtering sampler to an
       integer texture violates SDL's portable GPU contract. */
    SDL_GPUTexture *bindings[3]={r->dummy,r->dummy,r->dummy};
    bool bind=true;
    int blend=-1,hud=3;
    params.shade=-1;
    for(unsigned i=begin;i<end;i++){
        const hd_draw *d=hd_camera_draw(v,i);
        if(params.shadows && v->vertices[d->first].shadow.ids[0]==FC_SHADOW_FAN)continue;
        unsigned count=d->count,n=1;
        if(aa && !d->polygon)r->interleaved++;
        while(i+1<end){
            const hd_draw *next=hd_camera_draw(v,i+1);
            if(!contiguous(d,next,count) ||
               (params.shadows && v->vertices[next->first].shadow.ids[0]==FC_SHADOW_FAN))break;
            if(aa && !next->polygon)r->interleaved++;
            count+=next->count;
            ++i;
            ++n;
        }
        if(blend!=d->blend){
            blend=d->blend;
            SDL_BindGPUGraphicsPipeline(pass,r->pipeline[aa][blend]);
        }
        if(hud!=d->hud){
            hud=d->hud;
            bool seam=f->view && (hud==2 || hud==-2);
            int edge=seam?hud/2:(f->edge_hud && f->aspect==HD_ASPECT_EXPAND?hud:0);
            view_params vertex={(float)w,(float)h,margin*edge,0};
            SDL_SetGPUScissor(pass,seam && clip.w!=w?&full:&clip);
            SDL_PushGPUVertexUniformData(cmd,0,&vertex,sizeof vertex);
        }
        int detail=0;
        if(d->shade!=HD_SOLID){
            const hd_texture *t=v->textures+d->tex;
            const indexed_page *p=view->pages+t->slot;
            if(bindings[0]!=p->indices){
                bindings[0]=p->indices;
                bindings[1]=p->palette;
                bind=true;
            }
            if(f->texture_mode && d->world_texture){
                SDL_GPUTexture *art=prepared_art(r,t,f->texture_mode);
                if(art){
                    if(bindings[2]!=art){bindings[2]=art;bind=true;}
                    detail=fc_texture_scale(f->texture_mode);
                    s->art_draws+=n;
                }else if(t->original)s->art_deferred+=n;
            }
        }
        if(bind){
            SDL_BindGPUFragmentStorageTextures(pass,0,bindings,3);
            bind=false;
        }
        float midtones=d->world_texture?fc_midtone_gain(f->details):0;
        if(params.shade!=d->shade || params.detail!=detail || params.alpha!=d->alpha ||
           params.midtones!=midtones){
            params.shade=d->shade;
            params.detail=detail;
            params.alpha=d->alpha;
            params.midtones=midtones;
            SDL_PushGPUFragmentUniformData(cmd,0,&params,sizeof params);
        }
        SDL_DrawGPUPrimitives(pass,count,1,d->first,0);
        r->draws++;
        r->packets+=n;
    }
}

/* Split views occupy disjoint rectangles. Paint both polygon prefixes
   before resolving, then both sharp tails. A fitted map may have no
   antialiased packets, even if the other view needs four samples. */
static void describe_view(view_state *view,bool aa,hd_stats *s){
    const hd_camera *v=view->camera;
    const hd_presentation *f=&view->format;
    unsigned end=aa && f->antialias?v->draw_count:0;
    while(end && !hd_camera_draw(v,end-1)->polygon)end--;
    view->resolve_at=end;
    if(f->details&FC_LOOK_GLOW)s->soft_glows+=v->soft_glows;
    int receivers=fc_light_receivers(f->details);
    if(receivers){
        s->light_sources+=v->lamp_count;
        s->lit_faces+=hd_lit_faces(v,receivers);
    }
}
static bool draw_scene(fc_gpu_scene *r,hd_stats *s,bool preview){
    const hd_presentation *f=&r->main.format;
    bool split=r->left.camera!=NULL;
    picture *p=r->targets+(1-r->published);
    if(!resize_picture(r,p,f->width,f->height))return false;
    bool aa=use_samples(r,f->antialias || (split && r->left.format.antialias),p->w,p->h);
    describe_view(&r->main,aa,s);
    if(split)describe_view(&r->left,aa,s);
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(r->device);
    if(!cmd)return false;
    SDL_GPUCopyPass *copy=SDL_BeginGPUCopyPass(cmd);
    bool ok=true;
    if(preview){
        if(split)prepare_preview(r,copy,&r->left,s);
        prepare_preview(r,copy,&r->main,s);
    }
    if(!preview || r->restore_vertices){
        if(split)ok=upload_view(r,copy,&r->left,s);
        if(ok)ok=upload_view(r,copy,&r->main,s);
    }
    SDL_EndGPUCopyPass(copy);
    if(!ok){
        SDL_CancelGPUCommandBuffer(cmd);
        /* A cancelled historical draw must not leave the live frame
           believing its indices and palettes are already resident. */
        for(unsigned i=0;i<HD_MAX_TEXTURES;i++)
            r->main.pages[i].revision=r->left.pages[i].revision=0;
        return false;
    }
    const uint8_t *c=f->clear_rgba;
    SDL_GPUColorTargetInfo target={
        .texture=aa?r->samples:p->color,
        .clear_color={c[0]/255.f,c[1]/255.f,c[2]/255.f,c[3]/255.f},
        .load_op=SDL_GPU_LOADOP_CLEAR,.store_op=aa?SDL_GPU_STOREOP_RESOLVE:SDL_GPU_STOREOP_STORE,
        .resolve_texture=aa?p->color:NULL
    };
    if(aa){
        SDL_GPURenderPass *pass=SDL_BeginGPURenderPass(cmd,&target,1,NULL);
        if(split)draw_view(r,cmd,pass,&r->left,true,s);
        draw_view(r,cmd,pass,&r->main,true,s);
        SDL_EndGPURenderPass(pass);
        target=(SDL_GPUColorTargetInfo){.texture=p->color,.load_op=SDL_GPU_LOADOP_LOAD,
                                        .store_op=SDL_GPU_STOREOP_STORE};
    }
    SDL_GPURenderPass *pass=SDL_BeginGPURenderPass(cmd,&target,1,NULL);
    if(split)draw_view(r,cmd,pass,&r->left,false,s);
    draw_view(r,cmd,pass,&r->main,false,s);
    SDL_EndGPURenderPass(pass);
    if(!submit(r,cmd,true))return false;
    r->restore_vertices=false;
    s->msaa=aa;
    return true;
}

/* SDL's renderer interval zero prefers immediate over mailbox. Select
   the mode through the device for the entire lifetime of this backend.
   Do not mix in SDL_SetRenderVSync, which caches its own last choice.
   Return the shared window in the original synchronized SDR mode. */
static void present_mode(fc_gpu_scene *r,SDL_GPUPresentMode mode){
    if(!r->manage_mode || mode==r->mode)return;
    SDL_Window *window=SDL_GetRenderWindow(r->renderer);
    if(!SDL_SetGPUSwapchainParameters(r->device,window,SDL_GPU_SWAPCHAINCOMPOSITION_SDR,mode)){
        fprintf(stderr,"scene GPU presentation change failed: %s\n",SDL_GetError());
        r->manage_mode=false; /* Avoid retrying every frame. */
        return;
    }
    r->mode=mode;
    fprintf(stderr,"scene GPU present=%s playing=%d\n",
            mode==SDL_GPU_PRESENTMODE_MAILBOX?"mailbox":
            mode==SDL_GPU_PRESENTMODE_IMMEDIATE?"immediate":"vsync",r->playing);
}
static bool setup(void *state,bool active){
    fc_gpu_scene *r=state;
    if(r->playing || !r->manage_mode)return false;
    present_mode(r,active?r->menu_mode:SDL_GPU_PRESENTMODE_VSYNC);
    /* Extra hover redraws can fill a FIFO queue and stall input. */
    return active && r->manage_mode && r->mode==SDL_GPU_PRESENTMODE_MAILBOX;
}

static void select_cameras(fc_gpu_scene *r,const hd_camera *main,const hd_camera *left){
    r->main.camera=main;
    r->left.camera=left;
    if(main)r->main.format=main->presentation;
    if(left)r->left.format=left->presentation;
}
static int fc_gpu_frame(void *state,const hd_frame *f,hd_stats *s){
    fc_gpu_scene *r=state;
    r->main.camera=r->left.camera=NULL;
    int rc=hd_scene_decode(r->scene,f,s);
    if(rc!=1)return rc;
    r->playing=true;
    present_mode(r,r->play_mode);
    select_cameras(r,hd_scene_camera(r->scene,f->view),hd_scene_camera(r->scene,HD_VIEW_LEFT));
    if(!draw_scene(r,s,false)){
        snprintf(s->reason,sizeof s->reason,"GPU drawing: %.130s",SDL_GetError());
        return -1;
    }
    r->published=1-r->published;
    r->frames++;
    r->aa_frames+=s->msaa;
    return 1;
}
static unsigned fc_gpu_image(void *state){
    fc_gpu_scene *r=state;
    return 1+r->published;
}

static unsigned fc_gpu_redraw(void *state,const hd_camera *main,const hd_camera *left){
    fc_gpu_scene *r=state;
    const hd_camera *current=r->main.camera,*other=r->left.camera;
    hd_stats stats={0};
    select_cameras(r,main,left);
    /* A past camera needs its own geometry. Reuse prepared art, draw to
       the inactive slot and leave the published picture untouched. */
    bool ok=draw_scene(r,&stats,false);
    select_cameras(r,current,other);
    r->restore_vertices=true;
    return ok?2-r->published:0;
}

static void preview_format(view_state *view,int look,int mode){
    hd_presentation *f=&view->format;
    *f=view->camera->presentation;
    f->texture_mode=mode;
    f->details=fc_look_render(look);
    f->surface_shadows=look&FC_LOOK_SHADOW;
    f->smooth_textures=look&FC_LOOK_SMOOTH;
    f->antialias=look&FC_LOOK_AA;
    f->edge_hud=look&FC_LOOK_HUD;
}
static unsigned fc_gpu_preview(void *state,int look,int mode,hd_stats *s){
    fc_gpu_scene *r=state;
    *s=(hd_stats){0};
    if(!r->main.camera || (unsigned)mode>=FC_TEXTURE_COUNT)return 0;
    preview_format(&r->main,look,mode);
    if(r->left.camera)preview_format(&r->left,look,mode);
    if(!draw_scene(r,s,true))return 0;
    r->previews++;
    return 2-r->published;
}

bool fc_gpu_blit(fc_gpu_scene *r,const SDL_FRect *dest){
    SDL_Renderer *ren=r->renderer;
    return SDL_SetRenderDrawColor(ren,0,0,0,255) && SDL_RenderClear(ren) &&
           SDL_RenderTextureRotated(ren,r->targets[r->published].wrapper,NULL,dest,0,NULL,SDL_FLIP_VERTICAL);
}
static bool fc_gpu_ribbon(void *state,const SDL_Surface *surface,int x,int bottom){
    fc_gpu_scene *r=state;
    picture *p=r->targets+r->published;
    int y=bottom;
    if(x<0 || y<0 || surface->w>p->w-x || surface->h>p->h-y)return false;
    SDL_GPUTransferBuffer *b=copy_bytes(r,surface->pixels,surface->pitch*surface->h);
    if(!b)return false;
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(r->device);
    if(cmd){
        SDL_GPUCopyPass *pass=SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTextureTransferInfo src={.transfer_buffer=b,.pixels_per_row=surface->pitch/4};
        SDL_GPUTextureRegion dst={.texture=p->color,.x=x,.y=y,.w=surface->w,.h=surface->h,.d=1};
        SDL_UploadToGPUTexture(pass,&src,&dst,false);
        SDL_EndGPUCopyPass(pass);
    }
    SDL_ReleaseGPUTransferBuffer(r->device,b);
    return cmd && SDL_SubmitGPUCommandBuffer(cmd);
}

/* Read back only on an explicit request. The existing capture, live report
   and Pause consumers all expect a bottom-up surface for an HD frame. */
static SDL_Surface *fc_gpu_read(void *state,unsigned image){
    fc_gpu_scene *r=state;
    if(image<1 || image>2)return NULL;
    picture *p=r->targets+(image-1);
    if(!p->color)return NULL;
    unsigned pitch=p->w*4;
    SDL_Surface *s=NULL;
    SDL_GPUTransferBuffer *b=transfer(r,pitch*p->h,SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD);
    if(!b)return NULL;
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(r->device);
    if(!cmd)goto done;
    SDL_GPUCopyPass *copy=SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion src={.texture=p->color,.w=p->w,.h=p->h,.d=1};
    SDL_GPUTextureTransferInfo dst={.transfer_buffer=b};
    SDL_DownloadFromGPUTexture(copy,&src,&dst);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence *fence=SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if(!fence)goto done;
    bool ok=SDL_WaitForGPUFences(r->device,true,&fence,1);
    SDL_ReleaseGPUFence(r->device,fence);
    if(!ok)goto done;
    const Uint8 *pixels=SDL_MapGPUTransferBuffer(r->device,b,false);
    if(pixels){
        s=SDL_CreateSurface(p->w,p->h,SDL_PIXELFORMAT_RGBA32);
        if(s){
            for(int y=0;y<p->h;y++)
                memcpy((Uint8*)s->pixels+y*s->pitch,pixels+y*pitch,pitch);
            r->reads++;
        }
        SDL_UnmapGPUTransferBuffer(r->device,b);
    }
done:
    SDL_ReleaseGPUTransferBuffer(r->device,b);
    return s;
}

static void reset_view(fc_gpu_scene *r,view_state *view,art_page *art){
    for(int i=0;i<HD_MAX_TEXTURES;i++){
        release_texture(r,&view->pages[i].indices);
        release_texture(r,&view->pages[i].palette);
    }
    for(int i=0;i<FC_TEXTURE_SHEETS;i++){
        release_texture(r,&art[i].texture);
        art[i]=(art_page){0};
    }
    if(view->vertices)SDL_ReleaseGPUBuffer(r->device,view->vertices);
    *view=(view_state){0};
}
static void fc_gpu_reset(void *state){
    fc_gpu_scene *r=state;
    finish_scene(r);
    if(r->playing){
        r->playing=false;
        present_mode(r,SDL_GPU_PRESENTMODE_VSYNC);
    }
    reset_view(r,&r->main,r->art);
    reset_view(r,&r->left,r->split_art);
    if(r->scene)hd_scene_reset(r->scene);
}
static void fc_gpu_drop_targets(void *state){
    fc_gpu_scene *r=state;
    for(int i=0;i<2;i++)release_picture(r->targets+i);
    release_texture(r,&r->samples);
    r->sample_width=r->sample_height=0;
}
static void fc_gpu_close(void *state){
    fc_gpu_scene *r=state;
    if(!r)return;
    fprintf(stderr,"scene GPU counters frames=%u msaa=%u previews=%u reads=%u draws=%llu packets=%llu interleaved=%llu\n",
            r->frames,r->aa_frames,r->previews,r->reads,(unsigned long long)r->draws,
            (unsigned long long)r->packets,(unsigned long long)r->interleaved);
    fc_gpu_reset(r);
    present_mode(r,SDL_GPU_PRESENTMODE_VSYNC);
    fc_gpu_drop_targets(r);
    for(int i=0;i<2;i++){
        for(int j=0;j<BLENDS;j++)
            if(r->pipeline[i][j])SDL_ReleaseGPUGraphicsPipeline(r->device,r->pipeline[i][j]);
    }
    release_texture(r,&r->dummy);
    if(r->scene)hd_scene_destroy(r->scene);
    free(r);
}
static const char *fc_gpu_name(fc_gpu_scene *r){
    return SDL_GetStringProperty(SDL_GetGPUDeviceProperties(r->device),
                                 SDL_PROP_GPU_DEVICE_NAME_STRING,"unknown");
}

fc_gpu_scene *fc_gpu_open(SDL_Renderer *renderer){
    SDL_GPUDevice *d=SDL_GetGPURendererDevice(renderer);
    if(!d)return NULL;
    FcGpuProgram p=fc_gpu_embedded_program();
    /* A device may accept the shaders but lack one of the formats used
       for the index sheets and 16-bit palettes. Check before a visit. */
    bool indices=SDL_GPUTextureSupportsFormat(d,SDL_GPU_TEXTUREFORMAT_R8_UINT,
            SDL_GPU_TEXTURETYPE_2D,SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ);
    bool palette=SDL_GPUTextureSupportsFormat(d,SDL_GPU_TEXTUREFORMAT_R16_UINT,
            SDL_GPU_TEXTURETYPE_2D,SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ);
    if(!fc_gpu_compatible(p,SDL_GetGPUDeviceDriver(d),SDL_GetGPUShaderFormats(d),indices,palette))
        return NULL;
    fc_gpu_scene *r=calloc(1,sizeof *r);
    if(!r){SDL_OutOfMemory();return NULL;}
    r->device=d;
    r->renderer=renderer;
    r->scene=hd_scene_create(8192);
    if(!r->scene){free(r);SDL_OutOfMemory();return NULL;}
    SDL_ClearError();
    r->dummy=make_texture(r,SDL_GPU_TEXTUREFORMAT_R8_UINT,1,1,false);
    char error[512];
    if(!r->dummy)failure(error,sizeof error,"index texture");
    Uint64 start=SDL_GetTicksNS();
    if(!r->dummy || !pipelines(r,error,sizeof error)){
        fc_gpu_close(r);
        SDL_SetError("%s",error);
        return NULL;
    }
    fprintf(stderr,"scene GPU ready driver=%s device=%s pipelines=%d ms=%.2f format=%s\n",
            SDL_GetGPUDeviceDriver(d),fc_gpu_name(r),r->pipeline[1][BLENDS-1]?2*BLENDS:BLENDS,
            (SDL_GetTicksNS()-start)/1000000.,p.language);
    SDL_Window *window=SDL_GetRenderWindow(renderer);
    bool immediate=SDL_WindowSupportsGPUPresentMode(d,window,SDL_GPU_PRESENTMODE_IMMEDIATE);
    bool mailbox=SDL_WindowSupportsGPUPresentMode(d,window,SDL_GPU_PRESENTMODE_MAILBOX);
    fprintf(stderr,"scene GPU supported immediate=%d mailbox=%d\n",immediate,mailbox);
    int interval=0;
    SDL_PropertiesID props=SDL_GetRendererProperties(renderer);
    r->manage_mode=!SDL_GetHint(SDL_HINT_RENDER_VSYNC) &&
        SDL_GetRenderVSync(renderer,&interval) && interval==1 &&
        SDL_GetNumberProperty(props,SDL_PROP_RENDERER_OUTPUT_COLORSPACE_NUMBER,0)==SDL_COLORSPACE_SRGB;
    r->mode=SDL_GPU_PRESENTMODE_VSYNC;
    r->menu_mode=mailbox?SDL_GPU_PRESENTMODE_MAILBOX:SDL_GPU_PRESENTMODE_VSYNC;
    /* Preserve SDL's interval-zero preference order for HD gameplay. */
    r->play_mode=immediate?SDL_GPU_PRESENTMODE_IMMEDIATE:r->menu_mode;
    return r;
}

/* The player presents through the same SDL renderer as the menus. The
   offscreen test also uses blit directly to inspect pixels before swap. */
static fc_present_result present(void *state,const SDL_Rect *area){
    fc_gpu_scene *r=state;
    SDL_FRect dst={(float)area->x,(float)area->y,(float)area->w,(float)area->h};
    if(!fc_gpu_blit(r,&dst) || !SDL_RenderPresent(r->renderer))return FC_PRESENT_RETRY;
    /* SDL can accept the commands without acquiring a visible image. */
    SDL_Window *window=SDL_GetRenderWindow(r->renderer);
    if(SDL_GetWindowFlags(window)&(SDL_WINDOW_HIDDEN|SDL_WINDOW_MINIMIZED))
        return FC_PRESENT_HIDDEN;
    return FC_PRESENT_SHOWN;
}

fc_scene_backend fc_gpu_backend(fc_gpu_scene *r){
    return (fc_scene_backend){
        .state=r,.name=fc_gpu_embedded_program().label,.device=fc_gpu_name(r),
        .setup=setup,
        .close=fc_gpu_close,.reset=fc_gpu_reset,.drop_targets=fc_gpu_drop_targets,
        .prepare=fc_gpu_prepare,.frame=fc_gpu_frame,.image=fc_gpu_image,.preview=fc_gpu_preview,
        .decoded=r->scene,.redraw=fc_gpu_redraw,
        .ribbon=fc_gpu_ribbon,.present=present,.read=fc_gpu_read
    };
}
