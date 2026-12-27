/* Software composition is separate from the HD scene pass. The original
   game image is always RGB565. Intermediate targets belong to the window. */
#include "screen_internal.h"

typedef struct {
    SDL_Texture *texture;
    int width,height;
} Layer;

static Layer picture,blur,sharp;

static void release(Layer *layer) {
    if (layer->texture) SDL_DestroyTexture(layer->texture);
    *layer=(Layer){0};
}

void fc_screen_release_pixels(void) {
    release(&picture);
    release(&blur);
    release(&sharp);
}

static SDL_Texture *resize(SDL_Renderer *renderer,Layer *layer,int width,int height) {
    if (layer->texture && layer->width==width && layer->height==height) return layer->texture;
    release(layer);
    int input=layer==&picture;
    layer->texture=SDL_CreateTexture(renderer,input?SDL_PIXELFORMAT_RGB565:SDL_PIXELFORMAT_XRGB8888,
                                     input?SDL_TEXTUREACCESS_STREAMING:SDL_TEXTUREACCESS_TARGET,
                                     width,height);
    layer->width=width;
    layer->height=height;
    return layer->texture;
}

/* The same source can feed two independent targets. Letterboxing
   downsamples with linear filtering. Sharp scaling duplicates pixels
   by a whole factor before the final fractional stretch. */
static SDL_Texture *prepare_layer(SDL_Renderer *renderer,Layer *layer,int w,int h,SDL_ScaleMode filter) {
    SDL_Texture *target=resize(renderer,layer,w,h);
    if (!target || !SDL_SetRenderTarget(renderer,target)) return NULL;
    SDL_SetTextureScaleMode(picture.texture,filter);
    bool drawn=SDL_RenderTexture(renderer,picture.texture,NULL,NULL);
    SDL_SetRenderTarget(renderer,NULL);
    if (!drawn) return NULL;
    SDL_SetTextureScaleMode(target,SDL_SCALEMODE_LINEAR);
    return target;
}

static void draw_scanlines(SDL_Renderer *renderer,FcPictureLayout layout) {
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer,0,0,0,96);
    for (int line=0;line<layout.source.h;line++) {
        FcMenuView stripe=fc_scanline(layout,line);
        SDL_FRect area={(float)stripe.x,(float)stripe.y,(float)stripe.w,(float)stripe.h};
        SDL_RenderFillRect(renderer,&area);
    }
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
}

void fc_screen_draw_pixels(SDL_Renderer *renderer,FcScreenImage image,FcPictureLayout layout,
                           FcDisplayPixels output,FcScale filter,int bars) {
    SDL_Texture *source=resize(renderer,&picture,image.width,image.height);
    if (!source) return;
    int standard=image.width==640 && image.height==480;
    if (standard && fc_screen_player.software_picture &&
        (!fc_screen_player.original_play || fc_screen_player.original_play())) {
        const Uint8 *adjusted=fc_screen_player.software_picture();
        if (adjusted) {
            image.pixels=adjusted;
            image.pitch=1280;
        }
    }
    SDL_UpdateTexture(source,NULL,image.pixels,image.pitch);
    SDL_RenderClear(renderer);

    FcMenuView v=layout.destination;
    if (bars && (v.w<output.w || v.h<output.h)) {
        SDL_Texture *background=prepare_layer(renderer,&blur,24,15,SDL_SCALEMODE_LINEAR);
        if (background) {
            SDL_SetTextureColorMod(background,90,90,90);
            SDL_RenderTexture(renderer,background,NULL,NULL);
        }
    }

    int factor=layout.prescale;
    SDL_Texture *scaled=factor?prepare_layer(renderer,&sharp,image.width*factor,image.height*factor,
                                             SDL_SCALEMODE_NEAREST):NULL;
    if (!scaled) {
        scaled=source;
        SDL_SetTextureScaleMode(source,filter==FC_SCALE_SMOOTH?SDL_SCALEMODE_LINEAR:SDL_SCALEMODE_NEAREST);
    }
    SDL_Rect box={v.x,v.y,v.w,v.h};
    SDL_FRect dst;
    SDL_RectToFRect(&box,&dst);
    SDL_RenderTexture(renderer,scaled,NULL,&dst);
    if (filter==FC_SCALE_CRT && v.h>=2*image.height) draw_scanlines(renderer,layout);

    if (standard) {
        int handled=fc_screen_player.modal && fc_screen_player.modal(renderer,source,&box,output.w,output.h);
        if (!handled && fc_screen_player.paint) fc_screen_player.paint(renderer,source,&box,output.w,output.h);
    }
}
