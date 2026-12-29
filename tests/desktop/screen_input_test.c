/* Exercise the SDL presenter with a dummy video driver. No user files or
   game assets are required. */
#define fc_screen_present real_screen_present
#define fc_screen_settings real_screen_settings
#include "platform/fc_screen.h"
#include "platform/game_window.h"
#include "input/desktop_events.h"
#include "platform/game_memory.h"
#include "math/native_rng.h"
#include <SDL3/SDL_main.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>

/* Other host fixtures replace these three operations with observers. */
void real_screen_pump(void);
void real_screen_bind_surface(const Uint8 *pixels,int width,int height,int pitch);
void real_screen_publish_surface(const Uint8 *pixels,int flip);

static Uint16 pixels[480][640];
static int polls,frames,shows,paints,modals,scenes,classic,covered,handled;
static int clicks,steps,reserved,settings,toggles,intercept,focus,keys,mouse_block;
static Uint64 stamp;

void fc_exit_player(int code) { (void)code;abort(); }
static void poll(void) { polls++; }
static int original(void) { return classic; }
static void toggle(void) { toggles++; }
static void remember(const char *scale,int bars,int full) {
    assert(!strcmp(scale,"smooth") && bars && !full);
    settings++;
}
static int opening(const SDL_Event *event) {
    if (event->type!=SDL_EVENT_KEY_DOWN || event->key.scancode!=SDL_SCANCODE_SPACE) return 0;
    reserved++;
    return 1;
}
static int observe(const SDL_Event *event,int key) {
    if (event->type==SDL_EVENT_WINDOW_FOCUS_LOST) focus++;
    if (event->type==SDL_EVENT_KEY_DOWN && key=='A') {
        keys++;
        stamp=event->key.timestamp;
    }
    return intercept && key=='B';
}
static int wheel(int amount) { steps+=amount;return 1; }
static int mouse(int *x,int *y,int action) {
    if (!action) return 0;
    assert(*x==320 && *y==240);
    clicks++;
    return mouse_block;
}
static void frame(const Uint8 *p,int width,int height,int pitch,int bits) {
    assert(p==(const Uint8 *)pixels && width==640 && height==480 && pitch==1280 && bits==16);
    frames++;
}
static int scene(int w,int h,int out_w,int out_h) {
    assert(w==640 && h==480 && out_w>0 && out_h>0);
    scenes++;
    return handled;
}
static int modal(SDL_Renderer *renderer,SDL_Texture *image,const SDL_Rect *area,int w,int h) {
    assert(renderer && image && area->w<=w && area->h<=h);
    modals++;
    return covered;
}
static int paint(SDL_Renderer *renderer,SDL_Texture *image,const SDL_Rect *area,int w,int h) {
    assert(renderer && image && area->w<=w && area->h<=h && !covered);
    paints++;
    return 1;
}
static void show(SDL_Renderer *renderer) {
    shows++;
    assert(SDL_RenderPresent(renderer));
}

static void push(SDL_Event event) { assert(SDL_PushEvent(&event)); }
static void key(SDL_Scancode code,bool down,bool repeat,SDL_Keymod mod) {
    push((SDL_Event){.key={.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP,
        .windowID=fc_game_window_id(),.timestamp=12345678,.scancode=code,
        .down=down,.repeat=repeat,.mod=mod}});
}

static void keyboard(void) {
    intercept=1;
    key(SDL_SCANCODE_SPACE,true,false,0);
    key(SDL_SCANCODE_A,true,false,0);
    key(SDL_SCANCODE_A,true,true,0);
    key(SDL_SCANCODE_B,true,false,0);
    real_screen_pump();
    assert(reserved==1 && !fc_key_bits(32) && !fc_key_bits('B'));
    assert(keys==2 && stamp==12345678 && fc_key_bits('A')==0x81);
    key(SDL_SCANCODE_A,false,false,0);
    key(SDL_SCANCODE_KP_ENTER,true,false,SDL_KMOD_ALT);
    key(SDL_SCANCODE_F11,true,false,0);
    key(SDL_SCANCODE_F11,true,true,0);
    key(SDL_SCANCODE_F11,false,false,0);
    key(SDL_SCANCODE_RETURN,true,false,SDL_KMOD_ALT);
    key(SDL_SCANCODE_F12,true,false,0);
    real_screen_pump();
    assert(fc_key_bits('A')==1 && fc_key_bits(13)==0x81);
    assert(!fc_key_bits(122) && !fc_key_bits(123) && toggles==2 && !settings);
    classic=1;
    key(SDL_SCANCODE_KP_ENTER,false,false,0);
    key(SDL_SCANCODE_F12,true,false,0);
    key(SDL_SCANCODE_F12,true,true,0);
    key(SDL_SCANCODE_F12,false,false,0);
    push((SDL_Event){.window={.type=SDL_EVENT_WINDOW_FOCUS_LOST,.windowID=fc_game_window_id()}});
    real_screen_pump();
    assert(settings==1 && fc_key_bits(13)==1 && focus>=1);
    assert(!strcmp(fc_screen_settings(NULL,NULL),"smooth"));
    assert(!fc_screen_scale("unknown") && !fc_screen_scale(NULL));
    assert(!strcmp(fc_screen_settings(NULL,NULL),"smooth"));
    classic=0;
}

static int detach_on_release(const SDL_Event *event,int binding) {
    if (event->type!=SDL_EVENT_KEY_UP) return 0;
    assert(binding==13 && event->key.scancode==SDL_SCANCODE_RETURN);
    fc_screen_player.input_filter=NULL;
    return 0;
}

static void physical_keys(void) {
    static const struct { SDL_Scancode scan;unsigned binding; } examples[]={
        {SDL_SCANCODE_Z,'Z'}, {SDL_SCANCODE_1,'1'}, {SDL_SCANCODE_0,'0'},
        {SDL_SCANCODE_KP_1,97}, {SDL_SCANCODE_KP_0,96}, {SDL_SCANCODE_KP_DIVIDE,111},
        {SDL_SCANCODE_APOSTROPHE,222}, {SDL_SCANCODE_LEFTBRACKET,219},
        {SDL_SCANCODE_UP,38}, {SDL_SCANCODE_RIGHT,39}, {SDL_SCANCODE_F10,121},
        {SDL_SCANCODE_LSHIFT,16}, {SDL_SCANCODE_RCTRL,17}, {SDL_SCANCODE_LALT,18},
    };
    for (unsigned i=0;i<SDL_arraysize(examples);i++) key(examples[i].scan,true,false,0);
    real_screen_pump();
    for (unsigned i=0;i<SDL_arraysize(examples);i++) {
        assert(fc_key_bits(examples[i].binding)&128);
        key(examples[i].scan,false,false,0);
    }
    real_screen_pump();
    for (unsigned i=0;i<SDL_arraysize(examples);i++) assert(!(fc_key_bits(examples[i].binding)&128));

    /* A modal filter may detach while handling the release. The display
       shortcut must use the registration observed after that callback. */
    key(SDL_SCANCODE_RETURN,true,false,0);
    real_screen_pump();
    fc_screen_player.input_filter=detach_on_release;
    key(SDL_SCANCODE_RETURN,false,false,SDL_KMOD_ALT);
    real_screen_pump();
    assert(!fc_screen_player.input_filter && (fc_key_bits(13)&128));
    fc_screen_player.input_filter=observe;
    key(SDL_SCANCODE_RETURN,false,false,SDL_KMOD_ALT);
    real_screen_pump();
    assert(!(fc_key_bits(13)&128));
}

static void click(Uint8 button,bool down) {
    push((SDL_Event){.button={.type=down?SDL_EVENT_MOUSE_BUTTON_DOWN:SDL_EVENT_MOUSE_BUTTON_UP,
        .windowID=fc_game_window_id(),.button=button,.x=640,.y=480,.down=down}});
}

static void pointer(void) {
    Uint32 id=fc_game_window_id();
    mouse_block=1;
    click(SDL_BUTTON_LEFT,true);
    click(SDL_BUTTON_LEFT,false);
    push((SDL_Event){.wheel={.type=SDL_EVENT_MOUSE_WHEEL,.windowID=id,
                            .integer_y=3,.direction=SDL_MOUSEWHEEL_FLIPPED}});
    real_screen_pump();
    assert(clicks==2 && steps==-3 && !fc_key_bits(1));
    mouse_block=0;
    push((SDL_Event){.motion={.type=SDL_EVENT_MOUSE_MOTION,.windowID=id,.x=912,.y=340}});
    click(SDL_BUTTON_RIGHT,true);
    click(SDL_BUTTON_RIGHT,false);
    click(SDL_BUTTON_MIDDLE,true);
    click(SDL_BUTTON_MIDDLE,false);
    real_screen_pump();
    FcDesktopEvent event=fc_desktop_next();
    assert(event.kind==FC_DESKTOP_MOTION && event.x==456 && event.y==170);
    for (unsigned i=0;i<4;i++) {
        event=fc_desktop_next();
        assert(event.kind==FC_DESKTOP_BUTTON && event.x==320 && event.y==240);
        assert(event.button==(i<2?4u:2u) && event.down==!(i&1));
    }
    assert(clicks==6 && fc_desktop_next().kind==FC_DESKTOP_NONE);
}

/* A completed split frame has already consumed both camera draws. Pump,
   resize and present may show that image again or leave it on screen.
   Only the next world step can move the two travelling bolts. */
FcRecordPage fc_record_pages[FC_RECORD_PAGES];
void fc_check_emit_bolt(uint32_t span,int16_t width,uint32_t speed,uint32_t color,
                        const int32_t *start,const int32_t *end);
void fc_update_bolts(uint32_t ticks);
uint32_t fc_random_secondary(void);

static int skip_present;
static int defer(int flip,int unchanged,Uint32 elapsed) {
    (void)flip;(void)unchanged;(void)elapsed;
    return skip_present;
}

static FcRandomState effect_step(void) {
    fc_update_bolts(7);
    /* One particle sample and a drawing request from each camera. */
    fc_random_secondary();
    fc_random_primary();
    fc_random_primary();
    return fc_random_snapshot();
}

static void repeated_frame(void) {
    enum { NO_DISPLAY, SKIP, ORIGINAL, PAUSED, HD };
    enum { POOL=0x4a2aa0, FIRST=POOL+12, STRIDE=72, BYTES=12+2*STRIDE };
    const uint32_t two_free[]={FIRST,0,FIRST,FIRST+STRIDE};
    const int32_t origin[]={0,0,0},left[]={4096,0,0},right[]={0,0,4096};
    Uint8 before[BYTES],expected[BYTES];
    FcRandomState next;
    fc_screen_player.defer=defer;
    for (int schedule=NO_DISPLAY;schedule<=HD;schedule++) {
        assert(fc_game_storage_begin());
        Uint8 *pool=fc_game_pointer(POOL);
        memcpy(pool,two_free,sizeof two_free);
        fc_random_seed(8106);
        fc_check_emit_bolt(16,3,2048,fc_random_primary(),origin,left);
        fc_check_emit_bolt(16,3,2048,fc_random_primary(),origin,right);
        FcRandomState drawn=effect_step();
        memcpy(before,pool,BYTES);

        if (schedule!=NO_DISPLAY) {
            skip_present=schedule==SKIP;
            classic=schedule==ORIGINAL;
            covered=schedule==PAUSED;
            handled=schedule==HD;
            int attempts=scenes,swaps=shows;
            real_screen_publish_surface((const Uint8 *)pixels,1);
            assert(SDL_SetWindowSize(fc_screen_window(),800+schedule*16,600));
            real_screen_pump();
            fc_screen_present();
            assert(scenes-attempts==(schedule==SKIP?0:3));
            assert(shows-swaps==(classic||covered?3:0));
        }

        FcRandomState shown=fc_random_snapshot();
        assert(!memcmp(&shown,&drawn,sizeof drawn));
        assert(!memcmp(before,pool,BYTES));
        FcRandomState updated=effect_step();
        if (schedule==NO_DISPLAY) {
            assert(pool[12+58]==7 && pool[12+STRIDE+58]==7);
            assert(memcmp(before,pool,BYTES) && memcmp(&drawn,&updated,sizeof drawn));
            memcpy(expected,pool,BYTES);
            next=updated;
        } else {
            assert(!memcmp(expected,pool,BYTES));
            assert(!memcmp(&next,&updated,sizeof next));
        }
        fc_game_storage_end();
    }
    fc_screen_player.defer=NULL;
}

int main(void) {
    SDL_SetMainReady();
    fc_screen_player.frame=frame;
    fc_screen_player.poll=poll;
    assert(!fc_screen_open("headless",1) && !fc_screen_window());
    real_screen_bind_surface((const Uint8 *)pixels,640,480,1280);
    real_screen_publish_surface((const Uint8 *)pixels,1);
    assert(!frames);
    real_screen_pump();
    assert(polls==1 && frames==1);
    fc_screen_close();

    assert(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER,"dummy",SDL_HINT_OVERRIDE));
    assert(SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER,"software",SDL_HINT_OVERRIDE));
    assert(SDL_SetHintWithPriority(SDL_HINT_RENDER_VSYNC,"0",SDL_HINT_OVERRIDE));
    assert(!fc_screen_open("screen test",0));
    fc_bind_game_window(fc_screen_window());
    assert(fc_game_window_id());
    fc_desktop_begin(640,480);
    SDL_FlushEvents(SDL_EVENT_FIRST,SDL_EVENT_LAST);
    fc_screen_player=(FcScreenPlayer){
        .poll=poll,.frame=frame,.scene=scene,.modal=modal,.paint=paint,.show=show,
        .input_filter=observe,.opening_input=opening,.mouse=mouse,.wheel=wheel,
        .original_play=original,.toggle=toggle,.settings_changed=remember
    };
    real_screen_bind_surface((const Uint8 *)pixels,640,480,1280);
    fc_screen_present();
    assert(shows==1 && scenes==1 && modals==1 && paints==1);
    covered=1;
    real_screen_publish_surface((const Uint8 *)pixels,1);
    assert(shows==2 && scenes==2 && modals==2 && paints==1);
    handled=1;
    fc_screen_present();
    assert(shows==2 && scenes==3 && modals==2 && paints==1);
    keyboard();
    physical_keys();
    pointer();
    repeated_frame();
    push((SDL_Event){.window={.type=SDL_EVENT_WINDOW_CLOSE_REQUESTED,.windowID=fc_game_window_id()}});
    push((SDL_Event){.type=SDL_EVENT_QUIT});
    real_screen_pump();
    assert(fc_desktop_next().kind==FC_DESKTOP_CLOSE);
    assert(fc_desktop_next().kind==FC_DESKTOP_NONE);
    fc_bind_game_window(NULL);
    fc_screen_close();
    assert(!fc_screen_window());
    SDL_Quit();
    return 0;
}
