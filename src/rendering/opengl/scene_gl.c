/* A private core context draws HD frames. Return to SDL's context for
   menu and RGB565 presentation, including after a failed initialization. */
#include <stdio.h>
#include <stdlib.h>
#include "rendering/scene_backend.h"
#include <SDL3/SDL_opengl.h>
#include "hd_render.h"
#include "texture_cache.h"

typedef struct {
    SDL_Window *window,*previous_window;
    SDL_GLContext context,previous;
    hd_render *renderer;
    GLuint read_fbo;
    int width,height;
    PFNGLGENFRAMEBUFFERSPROC Gen;
    PFNGLDELETEFRAMEBUFFERSPROC Delete;
    PFNGLBINDFRAMEBUFFERPROC Bind;
    PFNGLFRAMEBUFFERTEXTURE2DPROC Attach;
    PFNGLCHECKFRAMEBUFFERSTATUSPROC Status;
    PFNGLBLITFRAMEBUFFERPROC Blit;
} gl_scene;

static void remember_context(gl_scene *gl){
    gl->previous_window=SDL_GL_GetCurrentWindow();
    gl->previous=SDL_GL_GetCurrentContext();
}
static bool begin(void *state){
    gl_scene *gl=state;
    remember_context(gl);
    return SDL_GL_MakeCurrent(gl->window,gl->context);
}
static bool restore_context(gl_scene *gl){
    if(SDL_GL_MakeCurrent(gl->previous_window,gl->previous))return true;
    fprintf(stderr,"scene failed to restore SDL context: %s\n",SDL_GetError());
    return false;
}
static void end(void *state){
    if(!restore_context(state))SDL_GL_MakeCurrent(NULL,NULL);
}
static void release(gl_scene *gl,bool bound){
    if(bound){
        if(gl->read_fbo)gl->Delete(1,&gl->read_fbo);
        hd_render_shutdown(gl->renderer);
    }else{
        /* Never delete this context's GL names in SDL's context. */
        hd_render_abandon(gl->renderer);
    }
    if(gl->previous==gl->context)SDL_GL_MakeCurrent(NULL,NULL);
    else end(gl);
    SDL_GL_DestroyContext(gl->context);
    free(gl);
}
static void close_scene(void *state){
    gl_scene *gl=state;
    bool bound=begin(gl);
    if(!bound)fprintf(stderr,"scene failed to bind OpenGL for shutdown: %s\n",SDL_GetError());
    release(gl,bound);
}

static void reset(void *state){
    gl_scene *gl=state;
    hd_render_reset(gl->renderer);
}
static void attach(gl_scene *gl,GLuint texture){
    gl->Attach(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
}
static void drop_targets(void *state){
    gl_scene *gl=state;
    gl->Bind(GL_READ_FRAMEBUFFER,gl->read_fbo);
    attach(gl,0);
    gl->Bind(GL_READ_FRAMEBUFFER,0);
    hd_render_drop_targets(gl->renderer);
    gl->width=gl->height=0;
}
static int warm(void *state,int mode,int look){
    gl_scene *gl=state;
    return hd_render_prepare_effects(gl->renderer,mode,look);
}
static void prepare(void *state,int mode,const fc_texture_page *pages,hd_stats *stats){
    gl_scene *gl=state;
    hd_render_prepare(gl->renderer,mode,pages,stats);
}
static unsigned image(void *state){
    gl_scene *gl=state;
    return hd_render_texture(gl->renderer);
}
static unsigned preview(void *state,int look,int mode,hd_stats *stats){
    gl_scene *gl=state;
    return hd_render_preview_mode(gl->renderer,look,mode,stats);
}
static unsigned redraw(void *state,const hd_camera *main,const hd_camera *left,hd_stats *preview_stats){
    gl_scene *gl=state;
    return hd_render_redraw(gl->renderer,main,left,preview_stats);
}
static int frame(void *state,const hd_frame *f,hd_stats *stats){
    gl_scene *gl=state;
    int rc=hd_render_frame(gl->renderer,f,stats);
    if(rc!=1)return rc;
    gl->Bind(GL_READ_FRAMEBUFFER,gl->read_fbo);
    attach(gl,image(gl));
    GLenum status=gl->Status(GL_READ_FRAMEBUFFER);
    gl->Bind(GL_READ_FRAMEBUFFER,0);
    if(glGetError()!=GL_NO_ERROR || status!=GL_FRAMEBUFFER_COMPLETE){
        snprintf(stats->reason,sizeof stats->reason,"incomplete scene attachment");
        return -1;
    }
    /* Blit the published frame at its own size, even after a comparison. */
    gl->width=f->width;
    gl->height=f->height;
    return 1;
}
static bool ribbon(void *state,const SDL_Surface *s,int x,int bottom){
    gl_scene *gl=state;
    if(x<0 || bottom<0 || s->w>gl->width-x || s->h>gl->height-bottom)
        return SDL_SetError("label outside scene");
    glBindTexture(GL_TEXTURE_2D,image(gl));
    glTexSubImage2D(GL_TEXTURE_2D,0,x,bottom,s->w,s->h,GL_RGBA,GL_UNSIGNED_BYTE,s->pixels);
    glBindTexture(GL_TEXTURE_2D,0);
    return glGetError()==GL_NO_ERROR || SDL_SetError("OpenGL label upload failed");
}
static fc_present_result present(void *state,const SDL_Rect *dst){
    gl_scene *gl=state;
    gl->Bind(GL_DRAW_FRAMEBUFFER,0);
    gl->Bind(GL_READ_FRAMEBUFFER,gl->read_fbo);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0,0,0,1);
    glClear(GL_COLOR_BUFFER_BIT);
    gl->Blit(0,0,gl->width,gl->height,dst->x,dst->y,dst->x+dst->w,dst->y+dst->h,
             GL_COLOR_BUFFER_BIT,GL_LINEAR);
    gl->Bind(GL_READ_FRAMEBUFFER,0);
    if(glGetError()!=GL_NO_ERROR){
        fprintf(stderr,"scene blit failed, reverting to software\n");
        return FC_PRESENT_FAILED;
    }
    return SDL_GL_SwapWindow(gl->window)?FC_PRESENT_SHOWN:FC_PRESENT_RETRY;
}
/* Pause may request the previous image. Reattach the live one even if
   the read fails so the next blit always presents the published frame. */
static SDL_Surface *read_image(void *state,unsigned texture){
    gl_scene *gl=state;
    int w,h;
    if(!hd_render_image_size(gl->renderer,texture,&w,&h))return NULL;
    SDL_Surface *bmp=NULL;
    gl->Bind(GL_READ_FRAMEBUFFER,gl->read_fbo);
    attach(gl,texture);
    if(gl->Status(GL_READ_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE){
        bmp=SDL_CreateSurface(w,h,SDL_PIXELFORMAT_RGBA32);
        if(bmp)glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,bmp->pixels);
    }
    attach(gl,image(gl));
    gl->Bind(GL_READ_FRAMEBUFFER,0);
    if(glGetError()!=GL_NO_ERROR){SDL_DestroySurface(bmp);return NULL;}
    return bmp;
}

static SDL_GLContext create_context(SDL_Window *window){
    int major,minor,profile;
    bool have_major=SDL_GL_GetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,&major);
    bool have_minor=SDL_GL_GetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,&minor);
    bool have_profile=SDL_GL_GetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,&profile);
#ifdef __APPLE__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,1);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,3);
#endif
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GLContext context=SDL_GL_CreateContext(window);
    if(have_major)SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,major);
    if(have_minor)SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,minor);
    if(have_profile)SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,profile);
    return context;
}
static void *load_gl(const char *name){return (void *)SDL_GL_GetProcAddress(name);}

bool fc_gl_backend(fc_scene_backend *out,SDL_Window *window,int w,int h,bool cache){
    const char *failure=h?"scene fallback":"live display unavailable";
    if(!window || !(SDL_GetWindowFlags(window)&SDL_WINDOW_OPENGL)){
        fprintf(stderr,"%s: window has no OpenGL surface\n",failure);
        return false;
    }
    gl_scene *gl=calloc(1,sizeof *gl);
    if(!gl){fprintf(stderr,"%s: out of memory\n",failure);return false;}
    gl->window=window;
    remember_context(gl);
    gl->context=create_context(window);
    if(!gl->context){
        fprintf(stderr,"%s: %s\n",failure,SDL_GetError());
#ifdef _WIN32
        /* WGL can bind a temporary context while negotiating a core
           profile. After rejection SDL can still cache the menu context
           as current. Detach first so restoring it performs a real bind. */
        if(gl->previous)SDL_GL_MakeCurrent(NULL,NULL);
#endif
        end(gl);
        free(gl);
        return false;
    }
    SDL_GL_SetSwapInterval(0);
#define PROC(field,name) if(!(gl->field=load_gl("gl" #name))){ \
    fprintf(stderr,"%s: missing gl%s\n",failure,#name);goto failed; }
    PROC(Gen,GenFramebuffers)
    PROC(Delete,DeleteFramebuffers)
    PROC(Bind,BindFramebuffer)
    PROC(Attach,FramebufferTexture2D)
    PROC(Status,CheckFramebufferStatus)
    PROC(Blit,BlitFramebuffer)
#undef PROC
    gl->Gen(1,&gl->read_fbo);
    if(!gl->read_fbo || glGetError()!=GL_NO_ERROR){
        fprintf(stderr,"%s: cannot create scene framebuffer\n",failure);
        goto failed;
    }
    char err[512]={0};
    gl->renderer=hd_render_create(load_gl,err,sizeof err);
    if(!gl->renderer){
        fprintf(stderr,"%s: %s\n",failure,err);
        goto failed;
    }
    if(cache)hd_render_set_enlarger(gl->renderer,fc_texture_cache_enlarge);
    const char *version=(const char *)glGetString(GL_VERSION);
    const char *device=(const char *)glGetString(GL_RENDERER);
    if(!version || !device){
        fprintf(stderr,"%s: cannot identify OpenGL device\n",failure);
        goto failed;
    }
    if(!restore_context(gl)){
        release(gl,false);
        return false;
    }
    fprintf(stderr,"scene OpenGL=%s device=%s target=%dx%d\n",version,device,w,h);
    *out=(fc_scene_backend){
        .state=gl,.name="OPENGL",.device=device,
        .begin=begin,.end=end,.close=close_scene,.reset=reset,.drop_targets=drop_targets,
        .warm=warm,.prepare=prepare,.frame=frame,.image=image,.preview=preview,
        .decoded=hd_render_decoded(gl->renderer),.redraw=redraw,
        .ribbon=ribbon,.present=present,.read=read_image
    };
    return true;
failed:
    release(gl,true);
    return false;
}
