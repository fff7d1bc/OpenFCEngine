/* A tiny real renderer test. No game files, profile or cache. Paint a
   synthetic camera, read the held picture, then check SDL's backbuffer
   before presenting it. Those two images have opposite row order. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <SDL3/SDL_main.h>
#include "rendering/gpu/scene_gpu.h"
#include "rendering/gpu/gpu_program.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/opengl/appearance.h"
#include "rendering/opengl/texture_cache.h"

enum { WIDTH=320,HEIGHT=240,BASE=0x10000,STEP=FC_DRAW_PACKET_BYTES,
       INDICES=STEP*6,PALETTE=INDICES+FC_PAGE_PIXELS };
static Uint8 commands[PALETTE+512];
static int reads;

/* This fixture has no original sheets. A draw must never start upscaling. */
int fc_texture_cache_enlarge(uint16_t *dst,const uint16_t *src,const uint8_t *indices,
                             const uint8_t *neutral,int mode){
    (void)dst;(void)src;(void)indices;(void)neutral;(void)mode;
    assert(!"unexpected texture reconstruction");
    return 0;
}
static const Uint8 *read_span(void *opaque,uint32_t address,size_t n){
    (void)opaque;
    reads++;
    unsigned offset=address-BASE;
    return offset<=sizeof commands && n<=sizeof commands-offset?commands+offset:NULL;
}
static void put16(Uint8 *p,unsigned n){p[0]=(Uint8)n;p[1]=(Uint8)(n>>8);}
static void put32(Uint8 *p,unsigned n){put16(p,n);put16(p+2,n>>16);}
static void quad(unsigned i,int x,int y,int w,int h,Uint8 red,Uint8 green,Uint8 blue,int blend){
    Uint8 *p=commands+i*STEP;
    if(i)put32(p-STEP,BASE+i*STEP);
    memset(p,0,STEP);
    p[FC_DRAW_COMMAND]=4|(blend?8:0);
    p[FC_DRAW_BLEND]=(Uint8)blend;
    p[FC_DRAW_COLOUR+1]=red;
    p[FC_DRAW_COLOUR+2]=green;
    p[FC_DRAW_COLOUR+3]=blue;
    for(unsigned j=0;j<4;j++){
        put16(p+fc_draw_x(0,j),8*(x+(j==1 || j==2?w:0)));
        put16(p+fc_draw_y(0,j),8*(y+(j>=2?h:0)));
    }
}
static void pixel(SDL_Surface *s,int x,int y,int r,int g,int b){
    Uint8 red,green,blue,a;
    assert(s && SDL_ReadSurfacePixel(s,x,y,&red,&green,&blue,&a));
    if(SDL_abs(red-r)>1 || SDL_abs(green-g)>1 || SDL_abs(blue-b)>1){
        fprintf(stderr,"at %d,%d expected %d,%d,%d got %d,%d,%d\n",x,y,r,g,b,red,green,blue);
        assert(false);
    }
}
static void inspect(SDL_Renderer *renderer,const fc_scene_backend *output){
    void *r=output->state;
    SDL_Surface *held=output->read(r,output->image(r));
    assert(held && held->w==WIDTH && held->h==HEIGHT);
    pixel(held,40,HEIGHT-1-20,255,0,0);
    pixel(held,40,HEIGHT-1-200,0,0,255);
    pixel(held,1,1,255,255,0);
    SDL_DestroySurface(held);
    assert(fc_gpu_blit(r,&(SDL_FRect){0,0,WIDTH,HEIGHT}));
    SDL_Surface *front=SDL_RenderReadPixels(renderer,NULL);
    assert(front && front->w==WIDTH && front->h==HEIGHT);
    pixel(front,40,20,255,0,0);
    pixel(front,40,200,0,0,255);
    pixel(front,1,HEIGHT-2,255,255,0);
    pixel(front,100,20,127,128,0);
    pixel(front,130,20,255,64,0);
    pixel(front,160,20,191,0,0);
    pixel(front,200,20,4,8,12);
    SDL_DestroySurface(front);
    assert(SDL_RenderPresent(renderer));
}

static void same_picture(const fc_scene_backend *output,unsigned image,const SDL_Surface *expected){
    SDL_Surface *actual=output->read(output->state,image);
    assert(actual && actual->w==expected->w && actual->h==expected->h);
    assert(actual->format==SDL_PIXELFORMAT_RGBA32 && actual->format==expected->format);
    for(int y=0;y<actual->h;y++){
        const Uint8 *a=(const Uint8 *)actual->pixels+y*actual->pitch;
        const Uint8 *b=(const Uint8 *)expected->pixels+y*expected->pitch;
        assert(!memcmp(a,b,4*actual->w));
    }
    SDL_DestroySurface(actual);
}

static void check_redraw(const fc_scene_backend *output,hd_frame f,const hd_camera *past,
                         const SDL_Surface *blue){
    void *r=output->state;
    /* Narrow the magenta quad. A stale vertex buffer leaves colour in
       the gap, while a stale palette turns the remaining strip blue. */
    put16(commands+STEP+fc_draw_x(0,0),8*240);
    put16(commands+STEP+fc_draw_x(0,3),8*240);
    f.serial++;
    hd_stats s;
    assert(output->frame(r,&f,&s)==1 && !s.uploads);
    const hd_camera *live=hd_scene_camera(output->decoded,HD_VIEW_SINGLE);
    assert(live && live!=past && live->serial==f.serial && live->texture_count==1);
    assert(live->textures->slot==past->textures->slot && live->textures->revision!=past->textures->revision);
    unsigned shown=output->image(r);
    SDL_Surface *magenta=output->read(r,shown);
    pixel(magenta,400,240,4,8,12);
    pixel(magenta,560,240,255,0,255);
    int before=reads;
    unsigned prior=output->redraw(r,past,NULL,NULL);
    assert(prior && prior!=shown && output->image(r)==shown);
    same_picture(output,prior,blue);
    same_picture(output,shown,magenta);

    /* A wider photo has its own unscaled pixel size and new vertices.
       The live 640x480 texture and camera must survive the round trip. */
    hd_vertex scratch[24];
    hd_camera wide;
    assert(live->vertex_count<=SDL_arraysize(scratch));
    hd_reframe(&wide,scratch,live,1280,720,FC_LOOK_CLASSIC,FC_TEXTURE_ORIGINAL);
    unsigned photo=output->redraw(r,&wide,NULL,&s);
    assert(photo && photo!=shown && output->image(r)==shown);
    SDL_Surface *full=output->read(r,photo);
    assert(full && full->w==1280 && full->h==720);
    pixel(full,760,360,4,8,12);
    pixel(full,1000,360,255,0,255);
    pixel(full,1260,360,4,8,12);
    SDL_DestroySurface(full);
    same_picture(output,shown,magenta);

    /* Compare Appearance must still use the live camera. Also exercise
       a direct return to gameplay without a preview to restore uploads. */
    unsigned preview=output->preview(r,FC_LOOK_CLASSIC,FC_TEXTURE_ORIGINAL,&s);
    assert(preview && preview!=shown && output->image(r)==shown);
    same_picture(output,preview,magenta);
    assert(output->redraw(r,past,NULL,NULL)==prior);
    assert(reads==before && hd_scene_camera(output->decoded,HD_VIEW_SINGLE)==live);
    assert(output->image(r)==shown && live->serial==f.serial);
    same_picture(output,shown,magenta);
    assert(output->frame(r,&f,&s)==1);
    same_picture(output,output->image(r),magenta);
    SDL_DestroySurface(magenta);
}

static void masked_add(const fc_scene_backend *output,const hd_camera *past){
    /* A flash over the last two texels of the indexed page. Only the
       indices control coverage. Red ramps with X, green and blue stay
       fixed, and the clear colour must still contribute on lit pixels. */
    hd_vertex triangle[]={
        {.x=0,  .y=0,  .u=-1.25f,.v=255.25f},
        {.x=256,.y=0,  .u= 2.75f,.v=255.25f,.r=1},
        {.x=0,  .y=256,.u=-1.25f,.v=259.25f}
    };
    for(unsigned i=0;i<SDL_arraysize(triangle);i++){
        triangle[i].g=0.25f;
        triangle[i].b=0.125f;
        triangle[i].bounds[2]=triangle[i].bounds[3]=255;
    }
    hd_draw flash={.count=3,.shade=HD_MASKED_ADD,.blend=HD_ADD,.alpha=1,.polygon=1,.world_texture=1};
    hd_camera view=*past;
    view.vertices=triangle;view.vertex_count=3;
    view.draws=&flash;view.draw_count=1;view.order=NULL;
    view.presentation.smooth_textures=1;
    view.presentation.texture_mode=FC_TEXTURE_4X;
    unsigned image=output->redraw(output->state,&view,NULL,NULL);
    assert(image);
    SDL_Surface *held=output->read(output->state,image);
    int top=view.presentation.height-1;
    /* floor(U) wraps -2 and -1 to 254 and 255. The next column and
       row wrap to index zero, even though its palette entry is white. */
    pixel(held, 8,top-20,12,72,44);
    pixel(held,16,top-20,20,72,44);
    pixel(held,79,top-20,83,72,44);
    pixel(held,80,top-20,4,8,12);
    pixel(held,32,top-47,36,72,44);
    pixel(held,32,top-48,4,8,12);
    SDL_DestroySurface(held);
}

static void indexed_page(const fc_scene_backend *output,hd_frame f){
    void *r=output->state;
    /* Two quads share a page. Index zero must leave the background visible
       even with a white palette entry. The right quad reads the last texel. */
    for(unsigned i=0;i<2;i++){
        quad(i,i*160,0,160,240,128,128,128,HD_OPAQUE);
        Uint8 *p=commands+i*STEP;
        p[FC_DRAW_COMMAND]=0x84;
        p[FC_DRAW_FORMAT]=HD_INDEXED_8BIT;
        memset(p+FC_DRAW_UV,i?255:0,8);
        put32(p+FC_DRAW_PIXELS,BASE+INDICES);
        put32(p+FC_DRAW_PALETTE,BASE+PALETTE);
    }
    commands[INDICES+FC_PAGE_PIXELS-2]=1;
    commands[INDICES+FC_PAGE_PIXELS-1]=255;
    put16(commands+PALETTE,0xffff);
    put16(commands+PALETTE+2,0xf820); /* Marked red next to blue for the flash mask. */
    put16(commands+PALETTE+510,0x001f);
    f.antialias=0;
    /* A separate decoder owns the old geometry and page while the live
       decoder reuses its arrays and updates the same texture slot. */
    hd_scene *history=hd_scene_create(f.width);
    assert(history && output->decoded && output->redraw && hd_scene_decode(history,&f,NULL)==1);
    const hd_camera *past=hd_scene_camera(history,HD_VIEW_SINGLE);
    assert(past && past->texture_count==1);
    SDL_Surface *blue=NULL;
    for(int frame=0;frame<3;frame++){
        if(frame==2)commands[PALETTE+511]=0xf8; /* Only the palette changes, blue to magenta. */
        hd_stats s;
        assert(output->frame(r,&f,&s)==1 && s.packets==2 && s.triangles==4);
        assert(s.textures==1 && s.uploads==(frame!=1) && s.cache_hits==2-s.uploads);
        SDL_Surface *held=output->read(r,output->image(r));
        pixel(held,160,240,4,8,12);
        pixel(held,480,240,frame==2?255:0,0,255);
        if(!frame)blue=held;
        else SDL_DestroySurface(held);
    }
    check_redraw(output,f,past,blue);
    masked_add(output,past);
    SDL_DestroySurface(blue);
    hd_scene_destroy(history);
    puts("GPU index zero, shared page, palette replacement, historical redraw and masked addition passed");
}

int main(void){
    SDL_SetMainReady();
    FcGpuProgram program=fc_gpu_embedded_program();
#ifdef __APPLE__
    assert(program.format==SDL_GPU_SHADERFORMAT_MSL);
#else
    assert(program.format==SDL_GPU_SHADERFORMAT_SPIRV);
#endif
    SDL_SetHint(SDL_HINT_GPU_DRIVER,program.driver);
    SDL_SetHint(SDL_HINT_RENDER_GPU_DEBUG,"1");
    if(!SDL_Init(SDL_INIT_VIDEO)){
        fprintf(stderr,"SDL video unavailable: %s\n",SDL_GetError());
        return 77;
    }
    SDL_Window *window=SDL_CreateWindow("Scene check",WIDTH,HEIGHT,SDL_WINDOW_HIDDEN);
    assert(window);
    SDL_Renderer *renderer=SDL_CreateRenderer(window,"gpu");
    if(!renderer){
        fprintf(stderr,"%s unavailable: %s\n",program.driver,SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 77;
    }
    /* Match the player's synchronized window. A mailbox can replace
       old hover frames. A forced interval always takes precedence. */
    bool automatic=!SDL_GetHint(SDL_HINT_RENDER_VSYNC);
    if(automatic)assert(SDL_SetRenderVSync(renderer,1));
    bool mailbox=automatic && SDL_WindowSupportsGPUPresentMode(
        SDL_GetGPURendererDevice(renderer),window,SDL_GPU_PRESENTMODE_MAILBOX);
    fc_gpu_scene *r=fc_gpu_open(renderer);
    if(!r)fprintf(stderr,"Cannot open %s scene: %s\n",program.driver,SDL_GetError());
    assert(r);
    fc_scene_backend active=fc_gpu_backend(r);
    const fc_scene_backend *output=&active;
    assert(output->state==r && !strcmp(output->name,program.label) && output->device);
    assert(output->setup && output->setup(r,true)==mailbox);
    assert(output->setup(r,true)==mailbox);
    assert(!output->setup(r,false));
    hd_stats s;
    hd_frame f={.read=read_span,.head=BASE,.width=WIDTH,.height=HEIGHT,
                .source_width=640,.source_height=480,.clear_rgba={4,8,12,255}};
    quad(0,20,10,160,40,128,0,0,HD_OPAQUE);
    quad(1,20,170,50,45,0,0,128,HD_OPAQUE);
    quad(2,90,10,24,40,0,128,0,HD_OVER);
    quad(3,120,10,24,40,0,32,0,HD_ADD);
    quad(4,150,10,24,40,32,0,0,HD_SUBTRACT);
    for(int aa=0;aa<=1;aa++){
        f.antialias=aa;
        assert(output->frame(r,&f,&s)==1);
        assert(!output->setup(r,true)); /* the HD camera owns presentation */
        assert(s.triangles==10);
        SDL_Surface *label=SDL_CreateSurface(8,4,SDL_PIXELFORMAT_RGBA32);
        assert(label && SDL_FillSurfaceRect(label,NULL,SDL_MapSurfaceRGB(label,255,255,0)));
        assert(output->ribbon(r,label,0,0));
        SDL_DestroySurface(label);
        inspect(renderer,output);
        unsigned shown=output->image(r);
        int before=reads;
        unsigned preview=output->preview(r,aa?0:FC_LOOK_AA,0,&s);
        assert(preview && preview!=shown && shown==output->image(r) && reads==before);
        SDL_Surface *other=output->read(r,preview);
        pixel(other,1,1,4,8,12);
        SDL_DestroySurface(other);
        inspect(renderer,output);
        f.head=BASE-1;
        assert(output->frame(r,&f,&s)==0);
        assert(!output->preview(r,0,0,&s) && shown==output->image(r));
        inspect(renderer,output);
        f.head=BASE;
    }
    /* Reject a mismatched right camera, then accept the next complete pair. */
    f.view=HD_VIEW_LEFT;
    assert(output->frame(r,&f,&s)==HD_BUFFERED);
    assert(!output->preview(r,0,0,&s));
    f.view=HD_VIEW_RIGHT;
    f.serial++;
    assert(output->frame(r,&f,&s)==0);
    f.view=HD_VIEW_LEFT;
    assert(output->frame(r,&f,&s)==HD_BUFFERED);
    f.view=HD_VIEW_RIGHT;
    assert(output->frame(r,&f,&s)==1);
    output->reset(r);
    assert(!output->preview(r,0,0,&s));
    output->drop_targets(r);
    assert(!output->read(r,1) && !output->read(r,2));
    f.view=HD_VIEW_SINGLE;
    f.width=640;
    f.height=480;
    assert(output->frame(r,&f,&s)==1);
    SDL_Surface *resized=output->read(r,output->image(r));
    assert(resized && resized->w==640 && resized->h==480);
    pixel(resized,80,480-1-40,255,0,0);
    SDL_DestroySurface(resized);
    indexed_page(output,f);
    output->reset(r);
    assert(output->setup(r,true)==mailbox);
    output->close(r);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    puts("GPU presentation, held images, blending and camera lifetime passed");
    return 0;
}
