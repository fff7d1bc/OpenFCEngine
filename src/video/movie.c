/* Host playback for the PC MPEG program streams. The guest owns
   clip selection, mission progress and repaint. No codecs or child windows
   are required from the Windows installation. */
#include <stdio.h>
#include <stdint.h>
#include "platform/game_window.h"
#include <SDL3/SDL.h>
#include "win32hle.h"
#include "movie.h"
#include "input/pad.h"

/* pl_mpeg.h is byte-identical to phoboslab/pl_mpeg at
   ec2011c8cfd97fb0db7c7fa3a34929d80712da32.
   SHA256 018f4f173940f6415441013434f609cdcc26a3821941e5d086cae7a53cfa5dfb.
   Keep the MIT notice with the decoder in the executable. */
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

typedef int (*paint_fn)(SDL_Renderer *,SDL_Texture *,const SDL_Rect *,int,int);
extern paint_fn fc_menu_paint;

typedef struct {
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    SDL_Rect logical;
    const char *name,*captures;
    paint_fn background;
    int shown,error;
    unsigned frames;
    float gain;
} movie;
static movie *in_menu;

static void paint(movie *m,SDL_Rect box){
    SDL_FRect dst;
    SDL_RectToFRect(&box,&dst);
    if(!SDL_RenderTexture(m->renderer,m->texture,NULL,&dst)){
        m->error=1;
        return;
    }
    if(!m->shown && m->captures){
        char path[2048];
        snprintf(path,sizeof path,"%s/movie-%s.bmp",m->captures,m->name);
        SDL_Surface *s=SDL_RenderReadPixels(m->renderer,&box);
        if(s)SDL_SaveBMP(s,path);
        if(s)SDL_DestroySurface(s);
    }
    m->shown++;
}

/* Briefing and Help are inset in the real menu. Keep the menu's exact
   fitted viewport, including DPI and the user's scaling preference. */
static int inset(SDL_Renderer *r,SDL_Texture *tex,const SDL_Rect *fit,int w,int h){
    movie *m=in_menu;
    if(m->background)m->background(r,tex,fit,w,h);
    SDL_Rect q=m->logical;
    paint(m,(SDL_Rect){fit->x+fit->w*q.x/640,fit->y+fit->h*q.y/480,
                       fit->w*q.w/640,fit->h*q.h/480});
    return 1;
}

static void video(plm_t *decoder,plm_frame_t *frame,void *user){
    (void)decoder;
    movie *m=user;
    if(!SDL_UpdateYUVTexture(m->texture,NULL,frame->y.data,frame->y.width,
                            frame->cb.data,frame->cb.width,frame->cr.data,frame->cr.width))
        m->error=1;
    m->frames++;
}
static void audio(plm_t *decoder,plm_samples_t *samples,void *user){
    (void)decoder;
    movie *m=user;
    for(unsigned i=0;i<samples->count*2;i++) samples->interleaved[i]*=m->gain;
    if(!fc_movie_audio_put(samples->interleaved,samples->count))
        plm_set_audio_enabled(decoder,0);
}

static int render(movie *m){
    int before=m->shown;
    if(m->logical.w==512){
        in_menu=m;
        m->background=fc_menu_paint;
        fc_menu_paint=inset;
        hle_screen_present();
        fc_menu_paint=m->background;
        in_menu=NULL;
    }else{
        /* Start/end clips occupy the original 640 by 398 box. Center at
           that display aspect on the actual drawable, allowing black bars. */
        int width,height;
        if(!SDL_GetCurrentRenderOutputSize(m->renderer,&width,&height))return 0;
        int w=SDL_min(width,height*m->logical.w/m->logical.h);
        int h=w*m->logical.h/m->logical.w;
        SDL_SetRenderDrawColor(m->renderer,0,0,0,255);
        SDL_RenderClear(m->renderer);
        paint(m,(SDL_Rect){(width-w)/2,(height-h)/2,w,h});
        SDL_RenderPresent(m->renderer);
    }
    return !m->error && m->shown>before;
}

int fc_movie_play(const char *file,const char *path,int x,int y,int w,int h,
                  int volume,int (*drive)(void),const char *captures){
    SDL_Window *window=fc_game_window();
    movie m={.logical={x,y,w,h},.name=file,.captures=captures};
    if(!window || !(m.renderer=SDL_GetRenderer(window)) || w<=0 || h<=0)return 0;
    plm_t *decoder=plm_create_with_filename(path);
    if(!decoder)return 0;
    /* Inspect packets too. Some PC program streams omit audio in their
       system headers. Never wait for a nonexistent audio device. */
    plm_probe(decoder,500*1024);
    int width=plm_get_width(decoder),height=plm_get_height(decoder);
    if(plm_get_num_video_streams(decoder) && width>0 && height>0 && plm_get_framerate(decoder)>0)
        m.texture=SDL_CreateTexture(m.renderer,SDL_PIXELFORMAT_IYUV,SDL_TEXTUREACCESS_STREAMING,width,height);
    if(!m.texture){
        plm_destroy(decoder);
        return 0;
    }
    SDL_SetTextureScaleMode(m.texture,SDL_SCALEMODE_LINEAR);
    plm_set_video_decode_callback(decoder,video,&m);
    int rate=plm_get_num_audio_streams(decoder)?plm_get_samplerate(decoder):0;
    int sound=rate>0 && fc_movie_audio_open(rate);
    Uint32 first_buffer_ms=0;
    if(sound){
        m.gain=SDL_clamp(volume,0,127)/127.0f;
        plm_set_audio_decode_callback(decoder,audio,&m);
        /* Keep the usual two MPEG frames of lead. For longer device
           periods, queue a whole period plus one frame. Limit read-ahead
           even if a driver reports an implausible buffer size. */
        double frame=(double)PLM_AUDIO_SAMPLES_PER_FRAME/rate;
        double period=fc_movie_audio_period_seconds();
        if(period>0.5)period=0.5;
        plm_set_audio_lead_time(decoder,frame+SDL_max(frame,period));
        plm_decode(decoder,0); /* Prime audio without advancing video time. */
        if(fc_movie_audio_start()){
            first_buffer_ms=(Uint32)((period+frame)*1000);
        }else{
            fc_movie_audio_close();
            sound=0;
        }
    }
    if(!sound)plm_set_audio_enabled(decoder,0);
    fprintf(stderr,"movie open=%s source=%dx%d box=%d,%d,%d,%d rate=%d sound=%d volume=%d\n",
            file,width,height,x,y,w,h,rate,sound,volume);
    for(unsigned key=1;key<256;key++)if(hle_input_vk(key)&128)hle_input_key_state(key,0);
    int cursor=SDL_CursorVisible();
    SDL_HideCursor();
    Uint32 start=SDL_GetTicks(),last=start-1,progress=start;
    const char *reason="error";
    while(!m.error){
        Uint32 now=SDL_GetTicks();
        unsigned frames=m.frames;
        if(!plm_has_ended(decoder))plm_decode(decoder,SDL_min(now-last,250u)/1000.0);
        last=now;
        if(m.error)break;
        if(m.frames!=frames){
            if(!render(&m))break;
            progress=now;
        }
        /* A clip shorter than one device period may finish before the
           first callback. Allow that callback while still accepting skip. */
        if(plm_has_ended(decoder) &&
           (now-start>=first_buffer_ms || !fc_movie_audio_pending())){
            if(m.shown)reason="end";
            break;
        }
        if(now-progress>1500 || (drive && !drive()))break;
        fc_pad_pump(FC_PAD_PANEL);
        SDL_Event e;
        if(!SDL_WaitEventTimeout(&e,5) || !fc_game_event(&e))continue;
        if(e.type==SDL_EVENT_QUIT || e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED){
            hle_post_message(hle_first_hwnd(),0x10,0,0);
            reason="quit";
            break;
        }
        if(e.type==SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button==SDL_BUTTON_LEFT){
            reason="click";
            break;
        }
        if(e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat && !(e.key.mod&SDL_KMOD_ALT)){
            SDL_Scancode key=e.key.scancode;
            if(key==SDL_SCANCODE_ESCAPE || key==SDL_SCANCODE_SPACE ||
               key==SDL_SCANCODE_RETURN || key==SDL_SCANCODE_KP_ENTER){
                reason="key";
                break;
            }
        }
    }
    unsigned pcm=sound?fc_movie_audio_close():0;
    fc_pad_pump(FC_PAD_OFF);
    if(cursor)SDL_ShowCursor();else SDL_HideCursor();
    SDL_DestroyTexture(m.texture);
    plm_destroy(decoder);
    fprintf(stderr,"movie close=%s reason=%s frames=%u shown=%d pcm=%u ms=%u\n",
            file,reason,m.frames,m.shown,pcm,(Uint32)SDL_GetTicks()-start);
    return SDL_strcmp(reason,"error")!=0;
}
