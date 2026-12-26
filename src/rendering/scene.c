/* The player submits a camera here before the software drawing pass.
   Keep the RGB565 frame for menus, comparisons and refused HD frames. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define WIN32_LEAN_AND_MEAN
#ifdef _WIN32
#include <windows.h>
#endif
#include "platform/game_window.h"
#include <SDL3/SDL.h>
#include "win32hle.h"
#include "scene_backend.h"
#include "scene.h"
#include "platform/display_mode.h"
#include "core/live_report.h"
#include "opengl/appearance.h"
#include "opengl/texture_mode.h"
#include "opengl/texture_source.h"
#include "opengl/texture_cache.h"
#include "ui/panel.h"
#include "opengl/shadow.h"
#include "opengl/local_lights.h"
#include "opengl/occlusion.h"
#include "opengl/wide.h"
#ifdef FC_HAS_SDL_GPU
#include "gpu/scene_gpu.h"
#include "gpu/gpu_program.h"
#endif

static fc_scene_backend output;
static struct {
    SDL_Window *window;
    SDL_ThreadID thread;
    int gpu_request,allow_switch;
    Uint64 first_draw_start;
    unsigned display_texture,frame_tick,generation;
    unsigned viewer_tick,omitted;
    int omit;
    unsigned submitted,shown,skipped,images,displayed;
    unsigned prev_submitted,prev_shown,prev_skipped,expanded;
    int w,h,expand,ready,frame_wide,frame_msaa;
    int pending,first_wide,first_map,frame_maps;
    unsigned pairs,left_wide,right_wide;
    hd_stats first;
    int texture_mode,compare_shots;
    unsigned art_uploads,art_draws,art_failures,art_deferred;
    unsigned light_sources,lit_faces,soft_glows;
    unsigned seen_lamps;
    const char *logs,*shots;
    winport_read_cache reads;
} scene;

/* A comparison is a pair of views of one completed submission. The
   decoder already owns the HD geometry. Copy the software pixels at the
   matching unlock, before either the pause dialog or a replay can clear
   the primary. Do not retain any pointer into the live packet arena. */
static struct {
    int armed,pending,ready;
    unsigned tick,serial;
    uint16_t classic[480][640];
} held;

void fc_scene_compare_arm(int on){
    held.armed=on && output.state;
    held.pending=held.ready=0;
}
int fc_scene_capturing(void){
    return output.state && (scene.h || held.armed);
}
int fc_scene_compare_pending(void){return held.pending;}
static void await_software_frame(unsigned tick,unsigned serial){
    held.pending=1;
    held.tick=tick;
    held.serial=serial;
}
void fc_scene_compare_hold(const uint8_t *pixels){
    if(!held.pending)return;
    held.pending=0;
    if(!pixels || held.serial!=MEM32(0x511f40))return;
    memcpy(held.classic,pixels,sizeof held.classic);
    held.ready=1;
}
int fc_scene_compare_ready(unsigned tick){
    return held.ready && output.decoded && scene.viewer_tick==tick && (!tick || held.tick==tick);
}

static unsigned current_image(void){
    return output.image(output.state);
}
static unsigned preview_image(int look,int mode,hd_stats *stats){
    return output.preview(output.state,look,mode,stats);
}
int fc_scene_texture(void){return scene.texture_mode;}
void fc_scene_set_texture(int mode){
    if(mode<0 || mode>=FC_TEXTURE_COUNT || mode==scene.texture_mode)return;
    scene.texture_mode=mode;
    fprintf(stderr,"texture session mode=%d\n",mode);
}

static const char *scene_driver(void){
    const char *choice=SDL_GetHint("OPENFC_RENDERER");
#ifdef FC_HAS_SDL_GPU
    FcGpuProgram p=fc_gpu_embedded_program();
    FcRendererChoice request=fc_gpu_select(p,choice);
    scene.gpu_request=request==FC_RENDER_GPU;
    if(scene.gpu_request){
        fprintf(stderr,"scene GPU request driver=%s format=%s\n",p.driver,p.language);
        SDL_SetHint(SDL_HINT_GPU_DRIVER,p.driver);
        return "gpu";
    }
    if(request==FC_RENDER_UNAVAILABLE)
        fprintf(stderr,"scene renderer %s unavailable in %s build, trying OpenGL\n",choice,p.language);
#else
    if(choice && *choice && SDL_strcasecmp(choice,"auto") && SDL_strcasecmp(choice,"opengl"))
        fprintf(stderr,"scene renderer %s unavailable in OpenGL-only build\n",choice);
#endif
    return "opengl";
}

void fc_scene_request(int height,int aspect,int probe,const char *logs) {
    if(probe && getenv("FC_HD_TEST")){
        if(strcmp(getenv("FC_HD_TEST"),"profile")){
            int n=atoi(getenv("FC_HD_TEST"));
            height=n/10;aspect=n%10;
        }
        scene.logs=logs;scene.shots=getenv("FC_SHOTS");
        const char *test=getenv("FC_TEXTURE_TEST");
        if(test){
            scene.compare_shots=!strcmp(test,"compare");
            /* The reference frame of a comparison always means Original,
               even if the isolated profile under test saved an upscale. */
            if(scene.compare_shots)fc_scene_set_texture(FC_TEXTURE_ORIGINAL);
            else if(test[0]>='0' && test[0]<'0'+FC_TEXTURE_COUNT && !test[1])
                fc_scene_set_texture(test[0]-'0');
        }
    }
    FcDisplayPixels target=fc_hd_target(height,aspect);
    /* Keep an HD-capable window even when starting in Original so a
       saved display change can take effect in the same session. */
    scene.allow_switch=SDL_GetHintBoolean("FC_LIVE_DISPLAY",true);
    if(!target.h && !scene.allow_switch)return;
    SDL_SetHint(SDL_HINT_RENDER_DRIVER,scene_driver());
    scene.h=target.h;
    scene.w=target.w;
    scene.expand=target.h && aspect!=FC_RATIO_4_3;
    fprintf(stderr,"scene request=%dx%d aspect=%d\n",scene.w,scene.h,aspect);
}
#ifdef FC_HAS_SDL_GPU
/* A working SDL renderer alone does not guarantee usable shaders, index
   textures or palettes. Decide before binding the window and menu state. */
int fc_scene_accept_renderer(SDL_Renderer *renderer){
    if(!scene.gpu_request)return 1;
    const char *name=SDL_GetRendererName(renderer);
    if(strcmp(name,"gpu")){
        fprintf(stderr,"scene GPU unavailable, SDL renderer=%s\n",name);
        return 1;
    }
    fc_gpu_scene *gpu=fc_gpu_open(renderer);
    if(!gpu)return 0;
    output=fc_gpu_backend(gpu);
    return 1;
}
#endif
static int enter(void) {
    return output.state && scene.thread==SDL_GetCurrentThreadID() &&
           (!output.begin || output.begin(output.state));
}
static void leave(void) {
    if(output.end)output.end(output.state);
}
typedef struct { int ww,wh,rw,rh,gw,gh,fullscreen; SDL_DisplayID display; } screen_size;
static screen_size last;
static SDL_AtomicInt dirty={1};
static bool SDLCALL video_event(void *arg,SDL_Event *e){
    (void)arg;
    if((fc_is_window_event(e->type) && fc_game_event(e)) ||
       (e->type>=SDL_EVENT_DISPLAY_FIRST && e->type<=SDL_EVENT_DISPLAY_LAST))
        SDL_SetAtomicInt(&dirty,1);
    return 1;
}
static void measure(SDL_Window *w){
    if(!w)return;
    screen_size v={0};
    v.display=SDL_GetDisplayForWindow(w);
    v.fullscreen=!!(SDL_GetWindowFlags(w)&SDL_WINDOW_FULLSCREEN);
    SDL_GetWindowSize(w,&v.ww,&v.wh);
    SDL_Renderer *renderer=SDL_GetRenderer(w);
    if(renderer)SDL_GetCurrentRenderOutputSize(renderer,&v.rw,&v.rh);
    if(output.state)SDL_GetWindowSizeInPixels(w,&v.gw,&v.gh);
    if(SDL_SetAtomicInt(&dirty,0) || memcmp(&v,&last,sizeof v)){
        const SDL_DisplayMode *desktop=SDL_GetDesktopDisplayMode(v.display);
        /* SDL reports the OS content scale relative to 96 logical DPI. */
        float dpi=96.0f*SDL_GetWindowDisplayScale(w);
        fprintf(stderr,"video display=%u desktop=%dx%d dpi=%.1f window=%dx%d output=%dx%d drawable=%dx%d requested=%dx%d fullscreen=%d\n",
            v.display,desktop?desktop->w:0,desktop?desktop->h:0,dpi,
            v.ww,v.wh,v.rw,v.rh,v.gw,v.gh,scene.w,scene.h,v.fullscreen);
        last=v;
    }
}
static void fit_scene(int *w,int *h){
    if((int64_t)*w*scene.h>(int64_t)*h*scene.w)*w=*h*scene.w/scene.h;
    else *h=*w*scene.h/scene.w;
}
fc_scene_display fc_scene_sizes(void){
    SDL_Window *window=fc_game_window();
    measure(window);
    if(fc_scene_active()){
        int w=last.gw,h=last.gh;
        fit_scene(&w,&h);
        return (fc_scene_display){output.name,1,{scene.w,scene.h},{w,h}};
    }
    /* Original draws its own 640x480 image. Identify the SDL presenter
       separately, even if an HD backend is ready for a later switch. */
    SDL_Renderer *renderer=window?SDL_GetRenderer(window):NULL;
    const char *driver=renderer?SDL_GetRendererName(renderer):NULL;
    if(driver && !strcmp(driver,"gpu")){
        SDL_GPUDevice *device=SDL_GetGPURendererDevice(renderer);
        driver=device?SDL_GetGPUDeviceDriver(device):NULL;
    }
    if(driver && !strcmp(driver,"software"))driver=NULL;
    return (fc_scene_display){driver,0,{640,480},{last.rw,last.rh}};
}
extern int (*fc_menu_paint)(SDL_Renderer *,SDL_Texture *,const SDL_Rect *,int,int);
static int (*menu_draw)(SDL_Renderer *,SDL_Texture *,const SDL_Rect *,int,int);
/* 4079B8 selects the tactical renderer instead of the usual 4079F0
   terrain path. 511d20 identifies the split-screen view, not map state. */
static int map_pass;
void fc_scene_map(int enabled){ map_pass=enabled; }
static int tactical(void){return map_pass && MEM32(0x511fb8)==4;}
static int overlay(SDL_Renderer *ren,SDL_Texture *tex,const SDL_Rect *dst,int w,int h){
    if(SDL_GetAtomicInt(&dirty))measure(fc_game_window());
    if((tactical()||MEM32(0x511fb8)==13) && *fc_mission()){
        SDL_Surface *s=fc_ribbon(fc_mission(),dst->h/480+1,0);
        if(s){
            SDL_Texture *caption=SDL_CreateTextureFromSurface(ren,s);
            if(caption){
                int height=dst->h/30;
                SDL_FRect box={dst->x+dst->h/60,dst->y+dst->h-3*height/2,s->w*height/s->h,height};
                SDL_RenderTexture(ren,caption,NULL,&box);
                SDL_DestroyTexture(caption);
            }
            SDL_DestroySurface(s);
        }
        return 1;
    }
    return menu_draw?menu_draw(ren,tex,dst,w,h):0;
}
static void map_label(int split){
    if(!scene.frame_maps || !*fc_mission())return;
    int w=split?scene.w/2:scene.w;
    int area=split?scene.h*2/3:scene.h*4/3;
    int scale=(scene.h+200)/400;
    if(split)scale=SDL_min(scale,(area-scene.h/30)/(6*(int)strlen(fc_mission())+5));
    SDL_Surface *s=fc_ribbon(fc_mission(),scale,1);
    if(!s)return;
    for(int view=0;view<=split;view++)if(scene.frame_maps&(1<<view)){
        int x=view*w+(w-area)/2+scene.h/60;
        if(!output.ribbon(output.state,s,x,scene.h/60))
            fprintf(stderr,"scene label failed: %s\n",SDL_GetError());
    }
    SDL_DestroySurface(s);
}
/* Release all HD targets on permanent failure. The SDL surface and
   software path stay available for the rest of the session. */
static void release_renderer(void){
    fc_scene_compare_arm(0);
    if(output.state)output.close(output.state);
    SDL_zero(output);
    scene.ready=scene.pending=0;
    scene.display_texture=0;
    fc_texture_enable(0);
}
int fc_scene_setup(int active){
    return output.setup && output.setup(output.state,active);
}
int fc_scene_present(int w,int h,unsigned *image) {
    *image=0;
    SDL_Window *window=fc_game_window();
    if(window!=scene.window || w<1 || h<1 || hle_screen_overlay_hook)return 0;
    unsigned phase=MEM32(0x511fb8);
    /* Dialog 166 runs in phase 8 (407E46 to 407FA5). After dismissal
       the game presents its empty dialog surface once before restoring
       play or leaving. Keep the last front buffer for that presentation.
       Active panels and the next gameplay or menu frame draw normally. */
    if(phase==8 || (phase==4 && (scene.pending || scene.omit)))return 1;
    if(!scene.ready || phase!=4 || !enter())return 0;
    if(!SDL_GetWindowSizeInPixels(window,&w,&h) || w<1 || h<1){leave();return 0;}
    int changed=SDL_GetAtomicInt(&dirty) || w!=last.gw || h!=last.gh;
    if(changed)measure(window);
    int dw=w,dh=h;
    fit_scene(&dw,&dh);
    int x=(w-dw)/2,y=(h-dh)/2;
    SDL_Rect dst={x,y,dw,dh};
    fc_present_result result=output.present(output.state,&dst);
    if(result==FC_PRESENT_RETRY){
        /* The surface can be briefly unavailable during a display change. */
        if(scene.skipped++<5)fprintf(stderr,"scene swap failed: %s\n",SDL_GetError());
    }else if(result==FC_PRESENT_HIDDEN){
        scene.skipped++;
    }else if(result==FC_PRESENT_SHOWN){
        if(!scene.shown && scene.first_draw_start)
            fprintf(stderr,"scene first presentation renderer=%s ms=%.2f\n",output.name,
                    (SDL_GetTicksNS()-scene.first_draw_start)/1000000.);
        if(changed || !scene.shown)fprintf(stderr,"scene display=%dx%d viewport=%d,%d %dx%d fullscreen=%d\n",
            w,h,x,y,dw,dh,(SDL_GetWindowFlags(window)&SDL_WINDOW_FULLSCREEN)!=0);
        scene.shown++;scene.displayed=scene.submitted;
        *image=scene.displayed;
        scene.display_texture=current_image();
    }
    leave();
    if(result==FC_PRESENT_FAILED)release_renderer();
    return result==FC_PRESENT_SHOWN || result==FC_PRESENT_HIDDEN;
}
void fc_scene_open(const char *binary) {
    fc_texture_enable(0);
    menu_draw=fc_menu_paint;
    fc_menu_paint=overlay;
    SDL_AddEventWatch(video_event,NULL);
    scene.window=fc_game_window();
    scene.thread=SDL_GetCurrentThreadID();
    if(!output.state && (scene.h || scene.allow_switch))
        fc_gl_backend(&output,scene.window,scene.w,scene.h,binary!=NULL);
    measure(scene.window);
    if(!output.state)return;
    /* Retain the source sheets for a paused comparison even when booting
       at 480p. This does not upscale or upload them in Classic play. */
    fc_texture_enable(1);
    if(binary)fc_texture_cache_begin(binary);
}
/* Called at mission entry and after appearance edits in Pause. Preparing
   every valid sheet includes custom maps, unseen rooms and both views. */
void fc_scene_prepare_textures(void) {
    if(!fc_scene_active() || !enter())return;
    Uint32 start=SDL_GetTicks();
    int warm=output.warm?output.warm(output.state,scene.texture_mode,fc_appearance()):0;
    int details=fc_look_render(fc_appearance());
    if(details)fprintf(stderr,"HD details=%d mode=%d\n",details,scene.texture_mode);
    if(warm)fprintf(stderr,"scene prepare blends=%d ms=%u\n",warm,(Uint32)SDL_GetTicks()-start);
    if(!scene.texture_mode){leave();return;}
    start=SDL_GetTicks();
    fc_texture_page pages[FC_TEXTURE_SHEETS];
    fc_texture_pages(pages);
    unsigned loaded=0;
    for(unsigned i=0;i<FC_TEXTURE_SHEETS;i++)loaded+=!!pages[i].serial;
    hd_stats s;
    output.prepare(output.state,scene.texture_mode,pages,&s);
    leave();
    scene.art_uploads+=s.art_uploads;
    scene.art_failures+=s.art_failures;
    fprintf(stderr,"texture ready mode=%d sheets=%u uploads=%u bytes=%u failures=%u ms=%u\n",
            scene.texture_mode,loaded,s.art_uploads,s.art_bytes,s.art_failures,(Uint32)SDL_GetTicks()-start);
}
static void discard_image(void){
    fc_scene_compare_arm(0);
    scene.generation++;
    map_pass=0;
    scene.viewer_tick=scene.omit=0;
    scene.pending=scene.frame_maps=0;
    scene.ready=0;
    scene.display_texture=0;
    scene.frame_wide=scene.frame_msaa=0;
}
void fc_scene_clear(void) {
    discard_image();
    if(enter()){
        output.reset(output.state);
        leave();
    }
}
/* Count only successfully attached HD pictures as expanded/fitted. The
   presenter can repeat a picture or skip it when the window is hidden. */
void fc_scene_report(unsigned visit) {
    unsigned submitted=scene.submitted-scene.prev_submitted;
    fprintf(stderr,"visit-render id=%u target=%dx%d active=%d wide=%d submitted=%u shown=%u skipped=%u expanded=%u fitted=%u\n",
            visit,scene.w,scene.h,fc_scene_active(),scene.expand,submitted,
            scene.shown-scene.prev_shown,scene.skipped-scene.prev_skipped,
            scene.expanded,submitted-scene.expanded);
    if(scene.viewer_tick)fprintf(stderr,"viewer pictures submitted=%u omitted=%u\n",
                                scene.submitted,scene.omitted);
    scene.prev_submitted=scene.submitted;
    scene.prev_shown=scene.shown;
    scene.prev_skipped=scene.skipped;
    scene.expanded=0;
    if(scene.pairs)fprintf(stderr,"split-render id=%u pairs=%u left-wide=%u right-wide=%u\n",
                          visit,scene.pairs,scene.left_wide,scene.right_wide);
    scene.pairs=scene.left_wide=scene.right_wide=0;
    if(scene.texture_mode || scene.art_draws || scene.art_failures)
        fprintf(stderr,"texture visit=%u mode=%d uploads=%u draws=%u failures=%u\n",
                visit,scene.texture_mode,scene.art_uploads,scene.art_draws,scene.art_failures);
    if(scene.art_deferred)fprintf(stderr,"texture deferred visit=%u draws=%u\n",visit,scene.art_deferred);
    if(scene.light_sources || scene.lit_faces || scene.soft_glows)
        fprintf(stderr,"HD details visit=%u lights=%u faces=%u glows=%u\n",
                visit,scene.light_sources,scene.lit_faces,scene.soft_glows);
    scene.light_sources=scene.lit_faces=scene.soft_glows=0;
    scene.seen_lamps=0;
    scene.art_uploads=scene.art_draws=scene.art_failures=scene.art_deferred=0;
}
void fc_scene_close(void) {
    SDL_RemoveEventWatch(video_event,NULL);
    fc_texture_cache_end();
    fc_menu_paint=menu_draw;
    if(output.state){
        fprintf(stderr,"scene totals submitted=%u shown=%u skipped=%u images=%u\n",scene.submitted,scene.shown,scene.skipped,scene.images);
        release_renderer();
    }
    SDL_zero(scene);
    SDL_zero(last);
    SDL_SetAtomicInt(&dirty,1);
}
int fc_scene_active(void){return scene.h && output.state;}
int fc_scene_play_ready(unsigned tick){
    return !fc_scene_active() || (scene.ready && !scene.pending && !scene.omit &&
                                !scene.frame_maps && scene.frame_tick==tick);
}
/* Preferences runs between missions. The SDL window, device, menu textures
   and input focus all outlive a choice of software or high resolution. */
int fc_scene_can_switch(void){
    return scene.allow_switch && output.state &&
           scene.thread==SDL_GetCurrentThreadID() && scene.window==fc_game_window();
}
int fc_scene_change(int height,int aspect){
    if(!fc_display_valid(height,aspect) || !fc_scene_can_switch() || scene.pending)return 0;
    unsigned phase=MEM32(0x511fb8);
    if(phase==4 || phase==8)return 0; /* no live play or retained Pause view */
    FcDisplayPixels target=fc_hd_target(height,aspect);
    if(!enter())return 0;
    output.reset(output.state);
    /* A pair of 4K images and their four-sample surface can occupy
       190 MiB. Keep them across visits only if they will be reused. */
    if(target.w!=scene.w || target.h!=scene.h)output.drop_targets(output.state);
    leave();
    discard_image();
    scene.w=target.w;
    scene.h=target.h;
    fc_texture_enable(1);
    scene.expand=target.h && aspect!=FC_RATIO_4_3;
    SDL_SetAtomicInt(&dirty,1);
    fprintf(stderr,"scene changed window=%u phase=%u height=%d aspect=%d active=%d render=%dx%d\n",
            SDL_GetWindowID(scene.window),phase,height,aspect,fc_scene_active(),
            scene.h?scene.w:640,scene.h?scene.h:480);
    return 1;
}
void fc_scene_viewer_step(unsigned tick,int omit){
    scene.viewer_tick=tick;
    scene.omit=omit;
    if(omit){
        fc_scene_compare_arm(0);
        /* Hold the window's front buffer. No past image or camera may
           be offered for inspection at this input. */
        scene.ready=scene.pending=0;
        scene.display_texture=0;
    }
}
int fc_scene_wide(void){
    if(scene.omit || !output.state || !(scene.expand || held.armed) || MEM32(0x511fb8)!=4)return 0;
    int margin=held.armed || scene.w*9==scene.h*16?427:256;
    if(!MEM8(0x511f54))return margin;
    return MEM32(0x511f50)==2?(margin+1)/2:0;
}
/* Accept only pinned image data and committed heap spans. Validate each
   region once per submitted list, since heap pages can be retired between
   submissions. This runs synchronously under the guest lock. */
static const uint8_t *read_guest(void *unused,uint32_t va,size_t n) {
    (void)unused;
    if(!n || n>1024*1024 || va>0x7effffffu-n ||
       !((va>=0x400000 && va+n<=0x520000)|| va>=0x10000000))return NULL;
    const uint8_t *p=hle_ptr(va);
    return winport_readable(&scene.reads,p,n)?p:NULL;
}
/* 40CAC0..40CB37 prepends a local extent and an origin to the empty
   bucket head. Only accept that exact pair. The separately sorted
   expanded list predates both control packets. Never edit either list. */
static uint32_t split_head(uint32_t root,unsigned view){
    if(view>1 || MEM32(0x511f50)!=2 || !read_guest(NULL,root,5) || MEM8(root+4))return 0;
    uint32_t size=MEM32(root);
    if(!read_guest(NULL,size,44) || MEM8(size+4)!=8 || MEM16(size+40)!=320 || MEM16(size+42)!=480)return 0;
    uint32_t offset=MEM32(size);
    if(!read_guest(NULL,offset,44) || MEM8(offset+4)!=16 ||
       MEM16(offset+40)!=320*view || MEM16(offset+42))return 0;
    return MEM32(offset);
}
static SDL_Surface *read_frame(unsigned image){
    return image?output.read(output.state,image):NULL;
}

static int save_shot(unsigned tick,int mode,unsigned texture){
    char path[2048];
    if(mode)snprintf(path,sizeof path,"%s/art-%d-%07u.bmp",scene.logs,mode,tick);
    else snprintf(path,sizeof path,"%s/scene-%07u.bmp",scene.logs,tick);
    SDL_Surface *bmp=read_frame(texture);
    if(!bmp)return 0;
    uint8_t *row=malloc(bmp->pitch);
    if(!row){SDL_DestroySurface(bmp);return 0;}
    for(int y=0;y<scene.h/2;y++){
        uint8_t *a=(uint8_t*)bmp->pixels+y*bmp->pitch,*b=(uint8_t*)bmp->pixels+(scene.h-y-1)*bmp->pitch;
        memcpy(row,a,bmp->pitch);memcpy(a,b,bmp->pitch);memcpy(b,row,bmp->pitch);
    }
    int ok=SDL_SaveBMP(bmp,path);
    free(row);SDL_DestroySurface(bmp);
    return ok;
}

static int shot_requested(unsigned tick){
    if(!scene.logs || !scene.shots)return 0;
    for(const char *p=scene.shots;p && *p;){
        if(strtoul(p,NULL,10)==tick)return 1;
        p=strchr(p,',');if(p)p++;
    }
    return 0;
}
/* Only for replay diagnostics. Record the first sighting of each source
   kind and the contributors at explicitly requested frame numbers. */
static void light_probe(unsigned tick,const hd_frame *frame,int picked){
    if(!scene.logs || !scene.shots || !fc_light_receivers(frame->details) || !frame->lights)return;
    static const char *names[]={
        "flash","beacon","glow","wide","trail","flame","burn","laser","electric"
    };
    _Static_assert(SDL_arraysize(names)==FC_LIGHT_KINDS,"name each light in the scene log");
    for(unsigned i=0;i<frame->lights->count;i++){
        const struct fc_light_source *s=frame->lights->sources+i;
        if(!picked && (scene.seen_lamps&(1u<<s->kind)))continue;
        scene.seen_lamps|=1u<<s->kind;
        fprintf(stderr,"light sample tick=%u view=%d kind=%s origin=%d,%d,%d reach=%.0f rgb=%.2f,%.2f,%.2f\n",
                tick,frame->view,names[s->kind],s->center.x,s->center.y,s->center.z,s->reach,
                s->rgb[0],s->rgb[1],s->rgb[2]);
    }
}
static void capture(unsigned tick) {
    scene.images+=save_shot(tick,0,current_image());
    /* Probe only. Reuse the exact draw list, light and camera for
       every variant. No simulation step or extra presentation. */
    if(scene.compare_shots && !scene.frame_maps){
        for(int mode=FC_TEXTURE_DIRECT;mode<FC_TEXTURE_COUNT;mode++){
            hd_stats s;
            unsigned preview=preview_image(fc_appearance(),mode,&s);
            int saved=save_shot(tick,mode,preview);
            fprintf(stderr,"texture shot=%u mode=%d uploads=%u bytes=%u draws=%u failures=%u saved=%d\n",
                    tick,mode,s.art_uploads,s.art_bytes,s.art_draws,s.art_failures,saved);
        }
    }
}
void fc_scene_draw(uint32_t head,unsigned tick) {
    int pending=scene.pending;
    scene.ready=scene.pending=0;
    held.pending=held.ready=0;
    if(!fc_scene_capturing() || MEM32(0x511fb8)!=4 ||
       MEM32(0x511f98)!=1280 || !MEM8(0x511ee0))return;
    scene.reads.count=0;
    int split=!!MEM8(0x511f54);
    unsigned view=split?MEM32(0x511d20):0;
    if(split){
        uint32_t draws=split_head(head,view);
        if(!draws || (view && !pending)){
            if(scene.skipped++<5)fprintf(stderr,"scene fallback tick=%u view=%u reason=%s\n",
                tick,view,draws?"missing first camera":"invalid split viewport");
            return;
        }
        head=draws;
    }
    if(scene.omit){
        /* Finish per-camera capture before the arena is reused. Return
           to the original software draw with its list intact. */
        fc_shadow_prepare(0,tick);
        if(split && !view)scene.pending=1;
        else scene.omitted++;
        return;
    }
    uint32_t gpu_head=fc_wide_head(head);
    /* If a map cannot safely supply the wider grid, keep a complete fitted
       picture using the stock list. Never display partial side triangles. */
    int capture_only=!scene.h;
    hd_frame frame={.read=read_guest,.head=gpu_head,
                    .width=capture_only?1920:scene.w,.height=capture_only?1080:scene.h,
                    .source_width=640,.source_height=480,
                    .view=split?(view?HD_VIEW_RIGHT:HD_VIEW_LEFT):HD_VIEW_SINGLE,
                    .serial=MEM32(0x511f40),
                    .aspect=gpu_head!=head?HD_ASPECT_EXPAND:HD_ASPECT_FIT,
                    .edge_hud=!!(fc_appearance()&FC_LOOK_HUD),.hud_side=fc_wide_hud_side,
                    .clear_rgba={0,0,0,255}};
    frame.antialias=!tactical() && (fc_appearance()&FC_LOOK_AA);
    frame.smooth_textures=!tactical() && (fc_appearance()&FC_LOOK_SMOOTH);
    frame.original=fc_texture_original;
    frame.texture_mode=tactical()?FC_TEXTURE_ORIGINAL:scene.texture_mode;
    frame.details=tactical()?0:fc_look_render(fc_appearance());
    frame.occlusion=fc_occlusion_prepare(frame.aspect==HD_ASPECT_EXPAND);
    if(!tactical()){
        /* Collect the camera effects together. Pause can toggle them
           independently after the draw packets expire. */
        frame.terrain=fc_terrain_prepare(frame.aspect==HD_ASPECT_EXPAND);
        if(frame.terrain)frame.impacts=fc_wide_impacts(frame.aspect==HD_ASPECT_EXPAND);
        if(frame.terrain){
            frame.lights=fc_lights_prepare(); /* also identifies visible flames */
            frame.fire=fc_fire_prepare(frame.aspect==HD_ASPECT_EXPAND);
        }
    }
    frame.shadows=fc_shadow_prepare(frame.aspect==HD_ASPECT_EXPAND,tick);
    frame.surface_shadows=!!(fc_appearance()&FC_LOOK_SHADOW);
    /* The only extra work on the Classic pause tick is CPU-side capture.
       Do not publish an HD frame, change present mode or advance time. */
    int compare=held.armed || (scene.viewer_tick && scene.h && scene.w*9==scene.h*16);
    int can_pair=compare && !tactical() && frame.aspect==HD_ASPECT_EXPAND &&
                 (!view || (scene.first_wide && !scene.first_map));
    if(capture_only){
        int rc=can_pair?hd_scene_decode(output.decoded,&frame,NULL):0;
        if(rc==HD_BUFFERED){
            scene.pending=scene.first_wide=1;
            scene.first_map=0;
        }else if(rc==1)await_software_frame(tick,frame.serial);
        return;
    }
    int picked=shot_requested(tick);
    light_probe(tick,&frame,picked);
    hd_stats s={0};
    if(!enter()){
        if(!scene.skipped++)fprintf(stderr,"scene skipped: wrong thread or context\n");
        return;
    }
    /* Time first use separately from shader and pipeline creation. Include
       the first camera in split mode and wait for an actual presentation. */
    if(!scene.first_draw_start)scene.first_draw_start=SDL_GetTicksNS();
    int rc=output.frame(output.state,&frame,&s);
    if(rc==HD_BUFFERED){
        /* 4076D0 reuses the packet arena between cameras. The host
           snapshot is independent now. Never present or capture half. */
        scene.pending=1;
        scene.first=s;
        scene.first_wide=frame.aspect==HD_ASPECT_EXPAND;
        scene.first_map=tactical();
        leave();
        return;
    }
    if(rc>0){
        if(can_pair)await_software_frame(tick,frame.serial);
        scene.art_uploads+=s.art_uploads;
        scene.art_draws+=s.art_draws;
        scene.art_failures+=s.art_failures;
        scene.art_deferred+=s.art_deferred;
        scene.light_sources+=s.light_sources;
        scene.lit_faces+=s.lit_faces;
        scene.soft_glows+=s.soft_glows;
        if(scene.logs && frame.details && scene.shots && *scene.shots &&
           (s.soft_glows || !scene.submitted))
            fprintf(stderr,"HD details tick=%u lights=%u faces=%u glows=%u\n",
                    tick,s.light_sources,s.lit_faces,s.soft_glows);
        if(s.art_uploads || s.art_failures || (s.art_draws && s.art_draws==scene.art_draws))
            fprintf(stderr,"texture frame=%u mode=%d uploads=%u bytes=%u draws=%u failures=%u\n",
                    tick,scene.texture_mode,s.art_uploads,s.art_bytes,s.art_draws,s.art_failures);
        scene.frame_maps=split?scene.first_map|(tactical()<<1):tactical();
        map_label(split);
        if(scene.frame_maps && scene.logs)fprintf(stderr,"tactical label tick=%u %s\n",tick,fc_mission());
        if(picked)capture(tick);
        scene.frame_wide=frame.aspect==HD_ASPECT_EXPAND;
        if(split){
            scene.pairs++;
            scene.left_wide+=scene.first_wide;scene.right_wide+=scene.frame_wide;
            scene.frame_wide|=scene.first_wide;
            s.packets+=scene.first.packets;s.triangles+=scene.first.triangles;
            s.cache_hits+=scene.first.cache_hits;s.skipped+=scene.first.skipped;
        }
        scene.frame_msaa=s.msaa;
        scene.frame_tick=tick;
        scene.ready=1;
        scene.expanded+=scene.frame_wide;
        if(!(scene.submitted++%500))
            fprintf(stderr,"scene frame tick=%u packets=%u triangles=%u uploads=%u hit=%u skipped=%u\n",
                    tick,s.packets,s.triangles,s.uploads,s.cache_hits,s.skipped);
    }
    leave();
    if(rc<=0){
        if(rc<0)release_renderer();
        if(scene.skipped++<5 || rc<0){
            fprintf(stderr,"scene fallback tick=%u packet=%x reason=%s\n",tick,s.refused_address,s.reason);
            const uint8_t *p=scene.logs?read_guest(NULL,s.refused_address,56):NULL;
            if(p){
                fprintf(stderr,"scene record=");
                for(unsigned i=0;i<56;i++)fprintf(stderr,"%02x",p[i]);
                fputc('\n',stderr);
            }
        }
    }
}

/* On an explicit request only. Take the unscaled game frame from the
   current submission, before the next swap or any pause-menu rendering. */
SDL_Surface *fc_report_pixels(fc_report_display *d,const uint8_t *px,int pitch){
    measure(scene.window);
    d->window_w=last.ww;d->window_h=last.wh;
    if(fc_scene_active() && scene.ready){
        if(!enter())return NULL;
        d->hd=1;d->wide=scene.frame_wide;d->msaa=scene.frame_msaa;
        d->output_w=last.gw;d->output_h=last.gh;
        snprintf(d->device,sizeof d->device,"%s / %s",output.name,output.device?output.device:"unknown");
        SDL_Surface *bmp=read_frame(current_image());
        leave();
        return bmp;
    }
    d->output_w=last.rw;d->output_h=last.rh;
    strcpy(d->device,"Software RGB565");
    SDL_Surface *copy=SDL_CreateSurface(640,480,SDL_PIXELFORMAT_RGB565);
    if(copy)for(int y=0;y<480;y++)memcpy((Uint8*)copy->pixels+y*copy->pitch,px+y*pitch,1280);
    return copy;
}

const hd_camera *fc_scene_cameras(unsigned tick,const hd_camera **left,unsigned *generation){
    /* A tactical map adds a ribbon after the draw list. Use full replay
       for it and for a refused scene instead of losing part of the view. */
    if(!scene.ready || scene.frame_maps || scene.frame_tick!=tick || !output.decoded)return NULL;
    *generation=scene.generation;
    *left=hd_scene_camera(output.decoded,HD_VIEW_LEFT);
    return hd_scene_camera(output.decoded,*left?HD_VIEW_RIGHT:HD_VIEW_SINGLE);
}
SDL_Surface *fc_scene_redraw(const hd_camera *main,const hd_camera *left){
    if(!scene.ready || !output.redraw || !main || main->presentation.width!=scene.w ||
       main->presentation.height!=scene.h || !enter())return NULL;
    SDL_Surface *frame=read_frame(output.redraw(output.state,main,left,NULL));
    leave();
    return frame;
}

static SDL_Surface *classic_picture(int look);
SDL_Surface *fc_scene_pause_frame(void){
    /* A swap can trail the submission by one frame. Use the same finished
       picture in Pause and Compare, even if the user missed that swap. */
    int pair=fc_scene_compare_ready(scene.viewer_tick);
    if(!fc_scene_active())return pair?classic_picture(fc_appearance()):NULL;
    if(scene.viewer_tick || pair){
        if(!scene.ready || scene.frame_tick!=(pair?held.tick:scene.viewer_tick))return NULL;
    }else if(!scene.display_texture || scene.submitted-scene.displayed>1)return NULL;
    if(!enter())return NULL;
    SDL_Surface *bmp=read_frame(scene.viewer_tick || pair?current_image():scene.display_texture);
    leave();
    if(bmp)fprintf(stderr,"pause backdrop displayed=%u submitted=%u size=%dx%d\n",
                   scene.displayed,scene.submitted,scene.w,scene.h);
    if(bmp && scene.viewer_tick)
        fprintf(stderr,"viewer image tick=%u submitted=%u displayed=%u omitted=%u\n",
                scene.frame_tick,scene.submitted,scene.displayed,scene.omitted);
    return bmp;
}

int fc_scene_compare_start(int *height,int *aspect){
    if(!fc_scene_compare_ready(scene.viewer_tick))return 0;
    *height=!scene.h?FC_RES_ORIGINAL:scene.h==2160?FC_RES_2160:
            scene.h==1080?FC_RES_1080:FC_RES_720;
    *aspect=!scene.expand?FC_RATIO_4_3:scene.w*9==scene.h*16?FC_RATIO_16_9:FC_RATIO_16_10;
    fprintf(stderr,"appearance freeze submitted=%u displayed=%u ready=%d tick=%u serial=%u\n",
            scene.submitted,scene.displayed,scene.ready,held.tick,held.serial);
    return 1;
}

static SDL_Surface *classic_picture(int look){
    SDL_Surface *frame=SDL_CreateSurface(640,480,SDL_PIXELFORMAT_RGB565);
    if(!frame)return NULL;
    int level=fc_brightness(look);
    for(int y=0;y<480;y++){
        uint16_t *row=(uint16_t *)((uint8_t *)frame->pixels+y*frame->pitch);
        if(!level)memcpy(row,held.classic[y],sizeof held.classic[y]);
        else for(int x=0;x<640;x++)row[x]=fc_midtone_565(held.classic[y][x],level);
    }
    return frame;
}

/* Repaint a retained view at a different resolution and aspect. Each
   change starts with the original camera, never the previous preview. */
static unsigned compare_hd(fc_picture pic,hd_stats *stats){
    const hd_camera *left=hd_scene_camera(output.decoded,HD_VIEW_LEFT);
    const hd_camera *main=hd_scene_camera(output.decoded,left?HD_VIEW_RIGHT:HD_VIEW_SINGLE);
    if(!main || main->serial!=held.serial || (left && left->serial!=held.serial))return 0;
    FcDisplayPixels size=fc_hd_target(pic.height,pic.aspect);
    hd_camera a,b;
    hd_vertex *scratch=NULL;
    if(size.w!=main->presentation.width || size.h!=main->presentation.height){
        unsigned count=main->vertex_count+(left?left->vertex_count:0);
        scratch=malloc((count?count:1)*sizeof *scratch);
        if(!scratch)return 0;
    }
    hd_reframe(&a,scratch,main,size.w,size.h,pic.look,pic.texture);
    if(left)hd_reframe(&b,scratch?scratch+main->vertex_count:NULL,left,
                       size.w,size.h,pic.look,pic.texture);
    unsigned image=output.redraw(output.state,&a,left?&b:NULL,stats);
    free(scratch);
    return image;
}

SDL_Surface *fc_scene_compare_frame(fc_picture pic,int *unavailable,enum fc_texture_status *coverage){
    if(!fc_scene_compare_ready(scene.viewer_tick) || !fc_display_valid(pic.height,pic.aspect) ||
       (unsigned)pic.texture>=FC_TEXTURE_COUNT)return NULL;
    *unavailable=0;
    *coverage=FC_TEXTURE_READY;
    if(pic.height==FC_RES_ORIGINAL)return classic_picture(pic.look);
    if(!enter())return NULL;
    int look=pic.look,mode=pic.texture;
    hd_stats s={0};
    unsigned preview=compare_hd(pic,&s);
    if(preview==scene.display_texture)scene.display_texture=0;
    SDL_Surface *bmp=read_frame(preview);
    leave();
    if(!bmp)return NULL;
    /* The render target's alpha belongs to the blending pass. It must
       never make windows or explosions transparent in the saved PNG. */
    if(bmp->format!=SDL_PIXELFORMAT_RGBA32 || !SDL_FlipSurface(bmp,SDL_FLIP_VERTICAL)){
        SDL_DestroySurface(bmp);
        return NULL;
    }
    for(int y=0;y<bmp->h;y++){
        uint8_t *row=(uint8_t *)bmp->pixels+y*bmp->pitch;
        for(int x=0;x<bmp->w;x++)row[x*4+3]=255;
    }
    *unavailable=(s.msaa?0:look&FC_LOOK_AA) | (int)s.missing_details;
    if(mode && !s.art_draws)*coverage=FC_TEXTURE_UNAVAILABLE;
    else if(mode && (s.art_deferred || s.art_failures))*coverage=FC_TEXTURE_PARTIAL;
    if(mode || s.art_failures)
        fprintf(stderr,"texture freeze=%u mode=%d uploads=%u bytes=%u draws=%u failures=%u\n",
                scene.submitted,mode,s.art_uploads,s.art_bytes,s.art_draws,s.art_failures);
    fprintf(stderr,"appearance preview frame=%u look=%d size=%dx%d serial=%u msaa=%d\n",
            scene.submitted,look,bmp->w,bmp->h,held.serial,s.msaa);
    return bmp;
}
