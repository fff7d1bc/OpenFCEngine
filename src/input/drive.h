#include "platform/rewrite_display_layout.h"
#include "platform/records.h"
#include "sdl_input.h"
static struct event { unsigned time, vk, state, scan; } input[1024];
static int next, count;
static unsigned stop=5500, snap, interval;
static const char *run;
static void configure(void) {
    run=getenv("FC_RUN");
    if (getenv("STOP")) stop=atoi(getenv("STOP"));
    if (getenv("SNAP")) interval=atoi(getenv("SNAP"));
    const char *s=getenv("KEYS");
    while (s && *s && count<1024) {
        struct event *e=input+count;
        if(sscanf(s,"%u:%x:%u:%x",&e->time,&e->vk,&e->state,&e->scan)<3) exit(64);
        count++;
        s=strchr(s,',');
        if(s) s++;
    }
}
static void drive(unsigned t) {
    while (next<count && t>=input[next].time) {
        struct event *e=&input[next++];
        fprintf(stderr,"event ms=%u VK=%02x state=%u\n",t,e->vk,e->state);
        inject(e->vk,e->state,e->scan);
    }
}
static void capture(const uint8_t *px,int w,int h,int pitch,int bpp) {
    unsigned ms=(Uint32)SDL_GetTicks()-start;
    if (!interval || !run || ms<snap || bpp!=16) return;
    snap=ms+interval;
    char path[2048];
    snprintf(path,sizeof path,"%s/%06u.bmp",run,ms);
    int rgb=fc_get_u8(PC_DISPLAY_RGB565);
    SDL_Surface *s=SDL_CreateSurfaceFrom(w,h,rgb?SDL_PIXELFORMAT_RGB565:SDL_PIXELFORMAT_XRGB1555,(void*)px,pitch);
    if(!s || !SDL_SaveBMP(s,path)) { fprintf(stderr,"capture error %s\n",SDL_GetError()); exit(73); }
    SDL_DestroySurface(s);
    fprintf(stderr,"snap %u ms=%u format=%d\n",frames,ms,rgb);
}
/* Each event is an ordinary virtual key transition before input sample N. */
static void replay(unsigned n) {
    static const char *s;
    if (n==1) s=getenv("REPLAY");
    while (s && *s) {
        struct event e={0};
        if(sscanf(s,"%u:%x:%u:%x",&e.time,&e.vk,&e.state,&e.scan)!=4 ||
           e.time<n || e.vk>=256 || e.state>1) exit(64);
        if(e.time>n) break;
        fprintf(stderr,"key sample=%u ms=%u vk=%x down=%u\n",n,(Uint32)SDL_GetTicks()-start,e.vk,e.state);
        inject(e.vk,e.state,e.scan);
        s=strchr(s,',');
        if(s) s++;
    }
}
