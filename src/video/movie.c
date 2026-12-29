/* Host playback for the PC MPEG program streams. The game owns
   clip selection, mission progress and repaint. No codecs or child windows
   are required from the Windows installation. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <SDL3/SDL.h>
#include "movie.h"

/* pl_mpeg.h is byte-identical to phoboslab/pl_mpeg at
   ec2011c8cfd97fb0db7c7fa3a34929d80712da32.
   SHA256 018f4f173940f6415441013434f609cdcc26a3821941e5d086cae7a53cfa5dfb.
   Keep the MIT notice with the decoder in the executable. */
/* Short streams can leave part of the final reference frame unwritten.
   Start with known pixels, independent of the previous allocation. */
#define PLM_MALLOC(size) calloc(1,(size))
#define PLM_REALLOC(ptr,size) realloc((ptr),(size))
#define PLM_FREE(ptr) free(ptr)
#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"
const char fc_pl_mpeg_notice[] =
    "PL_MPEG - https://github.com/phoboslab/pl_mpeg\n"
    "Copyright (c) Dominic Szablewski\n\n"
    "Permission is hereby granted, free of charge, to any person obtaining a copy "
    "of this software and associated documentation files (the \"Software\"), to deal "
    "in the Software without restriction, including without limitation the rights "
    "to use, copy, modify, merge, publish, distribute, sublicense, and/or sell "
    "copies of the Software, and to permit persons to whom the Software is "
    "furnished to do so, subject to the following conditions:\n\n"
    "The above copyright notice and this permission notice shall be included in all "
    "copies or substantial portions of the Software.\n\n"
    "THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR "
    "IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, "
    "FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE "
    "AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER "
    "LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, "
    "OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE "
    "SOFTWARE.\n";


_Static_assert(PLM_AUDIO_SAMPLES_PER_FRAME==1152,"MPEG frame duration changed");

struct FcMovie {
    plm_t *decoder;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    FcMovieSamples samples;
    float gain;
    unsigned frames;
    int error;
};

int fc_movie_paint(FcMovie *m,const SDL_Rect *box,int standalone,const char *capture){
    if(standalone){
        SDL_SetRenderDrawColor(m->renderer,0,0,0,255);
        SDL_RenderClear(m->renderer);
    }
    SDL_FRect dst;
    SDL_RectToFRect(box,&dst);
    int ok=SDL_RenderTexture(m->renderer,m->texture,NULL,&dst);
    if(ok && capture){
        SDL_Surface *s=SDL_RenderReadPixels(m->renderer,box);
        if(s)SDL_SaveBMP(s,capture);
        if(s)SDL_DestroySurface(s);
    }
    if(standalone)SDL_RenderPresent(m->renderer);
    return ok;
}

static void video(plm_t *decoder,plm_frame_t *frame,void *user){
    (void)decoder;
    FcMovie *m=user;
    if(!SDL_UpdateYUVTexture(m->texture,NULL,frame->y.data,frame->y.width,
                            frame->cb.data,frame->cb.width,frame->cr.data,frame->cr.width))
        m->error=1;
    m->frames++;
}
static void audio(plm_t *decoder,plm_samples_t *samples,void *user){
    FcMovie *m=user;
    if(!m->samples(samples->interleaved,samples->count,m->gain))
        plm_set_audio_enabled(decoder,0);
}

FcMovie *fc_movie_open(SDL_Window *window,const char *path,FcMovieSource *source){
    SDL_Renderer *renderer=window?SDL_GetRenderer(window):NULL;
    if(!renderer)return NULL;
    plm_t *decoder=plm_create_with_filename(path);
    if(!decoder)return NULL;
    /* Inspect packets too. Some PC streams omit audio in the headers. */
    plm_probe(decoder,500*1024);
    int w=plm_get_width(decoder),h=plm_get_height(decoder);
    SDL_Texture *texture=NULL;
    if(plm_get_num_video_streams(decoder) && w>0 && h>0 && plm_get_framerate(decoder)>0)
        texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_IYUV,SDL_TEXTUREACCESS_STREAMING,w,h);
    FcMovie *m=texture?SDL_calloc(1,sizeof *m):NULL;
    if(!m){
        if(texture)SDL_DestroyTexture(texture);
        plm_destroy(decoder);
        return NULL;
    }
    SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_LINEAR);
    m->decoder=decoder;
    m->renderer=renderer;
    m->texture=texture;
    plm_set_video_decode_callback(decoder,video,m);
    int rate=plm_get_num_audio_streams(decoder)?plm_get_samplerate(decoder):0;
    *source=(FcMovieSource){renderer,w,h,rate};
    return m;
}

static FcMovieFrame status(FcMovie *m){
    return (FcMovieFrame){m->frames,plm_has_ended(m->decoder),m->error};
}

FcMovieFrame fc_movie_start(FcMovie *m,float gain,double lead_seconds,FcMovieSamples samples){
    if(samples){
        m->gain=gain;
        m->samples=samples;
        plm_set_audio_decode_callback(m->decoder,audio,m);
        plm_set_audio_lead_time(m->decoder,lead_seconds);
        plm_decode(m->decoder,0); /* Prime without advancing video. */
    }else{
        plm_set_audio_enabled(m->decoder,0);
    }
    return status(m);
}

FcMovieFrame fc_movie_advance(FcMovie *m,double seconds){
    if(!plm_has_ended(m->decoder))plm_decode(m->decoder,seconds);
    return status(m);
}

void fc_movie_close(FcMovie *m){
    SDL_DestroyTexture(m->texture);
    plm_destroy(m->decoder);
    SDL_free(m);
}
