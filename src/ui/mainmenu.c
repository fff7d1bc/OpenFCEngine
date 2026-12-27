/* PC frontend. Present the game's four local layouts at the SDL
 * drawable size. Keep the map, rotating previews, stats, sounds, progression
 * and buttons in the game loop. The raw RGB565 frame stays untouched. */
#include "input/desktop_events.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <math.h>
#include <SDL3/SDL.h>
#include "platform/fc_screen.h"
#include "platform/records.h"
#include "mainmenu.h"
#include "menu_chime.h"
#include "panel.h"
#include "platform/display_mode.h"
#include "frontend.h"
#include "gameplay/rewrite_session_layout.h"
#include "rewrite_menu_layout.h"
#include "resources/native_bitmapio.h"
#include "resources/bitmap.h"
#include "resources/native_mediaops.h"
#include "maps/custom.h"
#include "input/pad.h"


enum { START, MAP, MODE, NEW_GAME, LOAD, SAVE, PREFS, HELP, QUIT_GAME,
       LEVEL_DOWN, LEVEL_UP, BRIEFING, REPLAYS, NETWORK, MOVIE, MAP_FIRST,
       EQUIPMENT=MAP_FIRST+FC_CAMPAIGN_SLOTS, REFRESH=EQUIPMENT+2*PC_MENU_GEAR_PER_PLAYER,
       PREV_PAGE, NEXT_PAGE,
       ROW, PAGE_SIZE=7, ACTIONS=ROW+PAGE_SIZE };
typedef struct {
    int x,y;                /* original button center */
    SDL_Rect hit;
    int enabled,visible;
} target;
typedef struct {
    int campaign,two,sky,map,level,max,wrap,custom;
    uint32_t panel,markers[FC_CAMPAIGN_SLOTS];
    target buttons[ACTIONS];
} layout;
static int focus=-1, displayed_focus=-1, key_focus, keyheld, press_x,press_y;
static SDL_Point last_pointer={-1,-1};
static struct {
    Uint64 until, interval, next;
    Uint64 start, last, longest;
    unsigned frames;
} motion;
static int first,pressed=-1,local_confirm;
static int replay_key,replay_pending,labels_unavailable;
static const char *captures;

void fc_frontend_blur(void){
    SDL_zero(motion);
    pressed=-1;
    key_focus=local_confirm=keyheld=0;
    replay_key=replay_pending=0;
    last_pointer=(SDL_Point){-1,-1};
}
void fc_custom_focus(void){
    first=fc_custom_index()<0?0:fc_custom_index()/PAGE_SIZE*PAGE_SIZE;
    pressed=-1;
    focus=MAP;
}
static target local(int x,int y,int w,int h,int enabled){
    return (target){x,y,{x-w/2,y-h/2,w,h},enabled,1};
}
static void select_map(int i){
    if(i<0 || i>=fc_custom_count())return;
    first=i/PAGE_SIZE*PAGE_SIZE;
    focus=ROW+i-first;
    fc_custom_select(i);
}
static void activate(int id,int key){
    if(id==REPLAYS)replay_pending=1;
    else if(id==REFRESH){
        fc_custom_scan();
        fc_custom_focus();
        focus=REFRESH;
    }else if(id==PREV_PAGE)select_map(first-PAGE_SIZE);
    else if(id==NEXT_PAGE)select_map(first+PAGE_SIZE);
    else if(id>=ROW){
        select_map(first+id-ROW);
        if(key)focus=START;
    }
    /* Replays uses the ordinary setup click. Custom keeps the mode chime. */
    fc_menu_chime(id==REPLAYS?FC_CHIME_PRESS:FC_CHIME_MODE);
}

enum { MAIN_MENU_BITMAP=0x499a7c, MAIN_MENU_ACTIVE=0x499a9c, MAIN_MENU_MISSION_PATH=0x4cdb00,
       MAIN_MENU_ATLAS=0x499aa4, MAIN_MENU_565=0x511ee0 };

int fc_mainmenu_active(void){
    return fc_get_u8(MAIN_MENU_ACTIVE) && !fc_get_u32(PC_PHASE) && !fc_get_u32(MAIN_MENU_BITMAP);
}

/* Compositors can carry the system cursor on the application's frames.
   The rotating ammo icons normally supply only about 32 frames/s. While
   the pointer moves, let the window refresh independently of those icons,
   including over empty space. Never draw from inside the event handler. */
static void pointer_moved(Uint64 now){
    if(now>=motion.until)SDL_zero(motion);
    motion.until=now+SDL_MS_TO_NS(50);
}

int fc_mainmenu_refresh_due(SDL_Window *window,unsigned elapsed_ms){
    int highlight=focus!=displayed_focus && elapsed_ms>=8;
    if(!highlight && !motion.until)return 0;
    if(fc_panel_active() || replay_pending || !fc_mainmenu_active())return 0;
    SDL_WindowFlags flags=SDL_GetWindowFlags(window);
    if(!(flags&SDL_WINDOW_INPUT_FOCUS) || flags&(SDL_WINDOW_HIDDEN|SDL_WINDOW_MINIMIZED)){
        SDL_zero(motion);
        return 0;
    }
    if(highlight)return 1;
    Uint64 now=SDL_GetTicksNS();
    if(now>=motion.until){
        SDL_zero(motion);
        return 0;
    }
    if(!motion.interval){
        const SDL_DisplayMode *mode=SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
        float hz=mode && mode->refresh_rate>0?mode->refresh_rate:60;
        motion.interval=(Uint64)(SDL_NS_PER_SECOND/(double)SDL_clamp(hz,30,240));
        Uint64 age=SDL_MS_TO_NS(elapsed_ms);
        motion.next=now+(age<motion.interval?motion.interval-age:0);
    }
    return now>=motion.next;
}

/* A primary blit can ask twice before painting. Only the paint consumes
   a deadline. Count normal frames too and never queue catch-up frames. */
static void setup_paint_started(Uint64 now){
    if(now>=motion.until){SDL_zero(motion);return;}
    if(now<motion.next || now-motion.next>motion.interval/2)motion.next=now;
    motion.next+=motion.interval;

    /* Once per run, report the first sustained sweep. These are paint
       starts. A compositor may still limit the actual display rate. */
    static int reported;
    if(reported)return;
    if(!motion.frames)motion.start=now;
    else if(now-motion.last>motion.longest)motion.longest=now-motion.last;
    motion.last=now;
    motion.frames++;
    if(now-motion.start>=SDL_MS_TO_NS(750)){
        fprintf(stderr,"setup pointer target=%.2f Hz paints=%.2f/s longest=%.2f ms\n",
                1e9/motion.interval,(motion.frames-1)*1e9/(now-motion.start),motion.longest/1e6);
        reported=1;
    }
}

/* The front-end atlas is one-based. Borrow the already decoded pictures
   without advancing the menu or changing its selection. */
static uint32_t picture(uint32_t id){
    uint32_t atlas=fc_get_u32(MAIN_MENU_ATLAS);
    if(!atlas || !id || id>fc_get_u32(atlas))return 0;
    uint32_t table=fc_get_u32(atlas+4);
    return table?fc_get_u32(mediaops_image_slot(table,id)):0;
}

/* 0040B820 rejects flags 4 (disabled) or 8 (hidden), including locked maps.
 * Use the same records for paint, mouse, keyboard and directional pad.
 * Four local layouts. The optional CW continuation has no map button. */
static target button(uint32_t base,int index,int x,int y,int w,int h){
    int flags=fc_get_u8(base+index*PC_MENU_BUTTON_BYTES+PC_MENU_BUTTON_FLAGS);
    return (target){x,y,{x-w/2,y-h/2,w,h},!(flags&12),!(flags&8)};
}
enum layout_use { MENU_INPUT, MENU_REPLAY_QUIT, MENU_BACKDROP };
static int menu_layout(layout *l,enum layout_use use){
    if(!fc_get_u8(MAIN_MENU_ACTIVE))return 0;
    /* A modal can show the idle setup page but owns all input and focus. */
    if(use==MENU_BACKDROP){
        if(!fc_panel_active() || fc_get_u32(PC_PHASE))return 0;
    }else if(fc_panel_active())return 0;
    /* A PA replay with no next recording cancels the queued map. The
       result handler can still load its bitmap. Only the replay driver
       may look up Quit behind that card once the menu is idle. Leave
       the bitmap owned by the normal menu teardown. */
    uint32_t bitmap=fc_get_u32(MAIN_MENU_BITMAP);
    if(bitmap && (use!=MENU_REPLAY_QUIT || fc_get_u32(PC_PHASE) || fc_get_u8(MAIN_MENU_MISSION_PATH)))return 0;
    uint32_t type=fc_get_u32(PC_PAGE_LAYOUT);
    switch(type){
    case PC_MENU_CW_SOLO: *l=(layout){.campaign=1};        break;
    case PC_MENU_CW_TWO:  *l=(layout){.campaign=1,.two=1}; break;
    case PC_MENU_PA_SOLO: *l=(layout){.sky=1};             break;
    case PC_MENU_PA_TWO:  *l=(layout){.two=1};             break;
    default: return 0;
    }
    if(bitmap && l->campaign)return 0;
    int count=l->campaign?FC_CAMPAIGN_SLOTS:FC_ASSAULT_SLOTS;
    l->map=fc_get_u8(l->campaign?PC_SAVE_CW:PC_SAVE_PA);
    if(l->map>=count)return 0;
    target *t=l->buttons;
    static const int primary[][5]={
        {11,484,304,126,25},{9,506,47,80,26},{8,506,77,80,26},
        {0,157,47,170,26},{1,157,77,170,26},{2,157,107,170,26},
        {5,157,244,170,26},{6,157,274,170,26},{7,157,304,170,26}};
    for(int i=0;i<9;i++){
        const int *p=primary[i];
        t[i]=button(PC_MENU_MAIN_BUTTONS,p[0],p[1],p[2],p[3],p[4]);
    }
    /* The library replaces Host Game visually. Never invoke its network
       callback or change the PC button table. Respect a hidden layout. */
    t[REPLAYS]=button(PC_MENU_MAIN_BUTTONS,3,157,162,170,26);
    t[REPLAYS].enabled=t[REPLAYS].visible && !labels_unavailable;
    /* The former Join button still routes to the local-only notice. */
    t[NETWORK]=button(PC_MENU_MAIN_BUTTONS,4,157,192,170,26);
    if(l->campaign)t[BRIEFING]=button(PC_MENU_MAIN_BUTTONS,10,339,304,126,25);
    uint32_t maps=l->campaign?PC_MENU_CW_BUTTONS:PC_MENU_PA_BUTTONS;
    l->panel=fc_get_u32(type+PC_MENU_MAP_PANEL);
    for(int i=0;i<count;i++){
        uint32_t b=maps+i*PC_MENU_BUTTON_BYTES,faces=fc_get_u32(b+16);
        uint32_t image=l->markers[i]=faces?picture(fc_get_u32(faces+4)):0;
        int x=fc_get_u32(b+8),y=fc_get_u32(b+12);
        /* This interior point belongs to exactly one stock rectangle on
           all fourteen maps, even where the bitmap corners overlap. */
        target *m=t+MAP_FIRST+i;
        *m=button(maps,i,x+16,y+18,0,0);
        if(image)m->hit=(SDL_Rect){x,y,fc_get_u32(image+BIO_WIDTH),fc_get_u32(image+BIO_HEIGHT)};
        if(l->campaign && i>(int8_t)fc_get_u8(PC_SAVE_UNLOCKED))m->enabled=0;
    }
    t[MOVIE]=button(maps,count,316,117,30,30);
    l->custom=!l->campaign && fc_custom_active();
    if(l->custom){
        for(int i=MOVIE;i<EQUIPMENT;i++)t[i]=(target){0};
        if(!fc_custom_count())t[START].enabled=0;
        t[REFRESH]=local(339,304,126,25,1);
        t[PREV_PAGE]=local(316,270,30,24,first>0);
        t[NEXT_PAGE]=local(508,270,30,24,first+PAGE_SIZE<fc_custom_count());
        for(int i=0;i<PAGE_SIZE && i+first<fc_custom_count();i++)
            t[ROW+i]=local(412,112+21*i,220,21,1);
    }
    for(int i=0;i<(l->two?2:1)*PC_MENU_GEAR_PER_PLAYER;i++){
        uint32_t base=i<PC_MENU_GEAR_PER_PLAYER?PC_MENU_GEAR_P1:PC_MENU_GEAR_P2;
        int n=i%PC_MENU_GEAR_PER_PLAYER;
        uint32_t b=base+n*PC_MENU_BUTTON_BYTES;
        int weapon=n<PC_MENU_WEAPON_ARROWS;
        t[EQUIPMENT+i]=button(base,n,fc_get_u32(b+8)+(weapon?9:7),
                              fc_get_u32(b+12)+(weapon?5:11),weapon?24:20,weapon?16:24);
    }
    if(l->sky){
        /* Progress counts completed levels. Completion of 10 enables wrap. */
        l->level=fc_get_u8(PC_SAVE_SELECTED+l->map)+1;
        int complete=fc_get_u8(PC_SAVE_RANK+l->map);
        l->max=complete>=FC_LAST_DIFFICULTY?FC_ASSAULT_LEVELS:complete+1;
        l->wrap=complete==FC_ASSAULT_LEVELS;
        t[LEVEL_DOWN]=button(PC_MENU_LEVEL_BUTTONS,1,335,464,29,25);
        t[LEVEL_UP]=button(PC_MENU_LEVEL_BUTTONS,0,423,464,29,25);
    }
    if(use!=MENU_BACKDROP && focus>=0 && !t[focus].enabled)focus=-1;
    return 1;
}
static int read_layout(layout *l){
    return menu_layout(l,MENU_INPUT);
}
int fc_frontend_setup(void){
    layout l;
    return read_layout(&l);
}
int fc_mainmenu_take_replays(void){
    if(!replay_pending)return 0;
    replay_pending=0;
    layout l;
    if(!read_layout(&l) || !l.buttons[REPLAYS].enabled)return 0;
    fprintf(stderr,"replay library requested\n");
    return 1;
}
int fc_frontend_replay_target(int loaded,int finished,int *x,int *y){
    layout l;
    if(!menu_layout(&l,loaded && finished?MENU_REPLAY_QUIT:MENU_INPUT))return 0;
    target *t=l.buttons+(finished?QUIT_GAME:loaded?START:LOAD);
    if(!t->enabled)return 0;
    *x=t->x;
    *y=t->y;
    return 1;
}
static int map_region(int id){
    return id>=MAP_FIRST && id<EQUIPMENT;
}
typedef struct {uint8_t *pixels;int pitch,w,h;} map_pixels;
typedef struct {map_pixels marker,base;int dx,dy,shift;} district;
static int map_surface(uint32_t image,map_pixels *p){
    FcSurface surface;
    if(!fc_bitmap_surface(image,&surface))return 0;
    *p=(map_pixels){surface.pixels,surface.pitch,surface.width,surface.height};
    return p->w>0 && p->w<=640 && p->h>0 && p->h<=480 && p->pitch>=2*p->w;
}
static int district_art(const layout *l,int id,district *d){
    SDL_Rect r=l->buttons[id].hit;
    if(!l->panel || !map_surface(l->markers[id-MAP_FIRST],&d->marker) ||
       !map_surface(picture(fc_get_u32(l->panel+8)),&d->base))return 0;
    d->dx=r.x-fc_get_u32(l->panel);
    d->dy=r.y-fc_get_u32(l->panel+4);
    d->shift=fc_get_u8(MAIN_MENU_565)?6:5;
    return r.w==d->marker.w && r.h==d->marker.h && d->dx>=0 && d->dy>=0 &&
           d->dx+r.w<=d->base.w && d->dy+r.h<=d->base.h;
}
static uint16_t map_pixel(const map_pixels *p,int x,int y){
    uint16_t pixel;
    memcpy(&pixel,p->pixels+p->pitch*y+2*x,sizeof pixel);
    return pixel;
}
/* Markers also carry the coast and adjacent districts. Ignore the dim
   green backing and compare against the original panel. A selected
   district can replace a brighter border where the two maps differ. */
static int district_sample(const district *d,int x,int y){
    if(x<0 || y<0 || x>=d->marker.w || y>=d->marker.h)return 0;
    uint16_t color=map_pixel(&d->marker,x,y);
    int green=(color>>d->shift)&31;
    if(green<9 || green<=(color&31) || green<=(color>>(d->shift+5)))return 0;
    int base=(map_pixel(&d->base,x+d->dx,y+d->dy)>>d->shift)&31;
    return abs(green-base)>=3?green:0;
}
/* The maps are not perfectly registered along the coast. Bridge a
   single missing pixel between two samples of the same district. */
static int district_ink(const district *d,int x,int y){
    int g=district_sample(d,x,y);
    if(g)return g;
    g=district_sample(d,x-1,y);
    if(g && district_sample(d,x+1,y))return g;
    g=district_sample(d,x,y-1);
    return g && district_sample(d,x,y+1)?g:0;
}
static int district_at(const layout *l,SDL_Point mouse){
    int found=-1,best=0;
    for(int id=MAP_FIRST;id<EQUIPMENT;id++){
        const SDL_Rect *r=&l->buttons[id].hit;
        if(!SDL_PointInRect(&mouse,r))continue;
        if(found<0)found=0; /* inside a bitmap, possibly outside its outline */
        district d;
        int score=district_art(l,id,&d)?district_ink(&d,mouse.x-r->x,mouse.y-r->y):1;
        if(score>best){best=score;found=id;}
    }
    return found;
}
/* Return true for a left button event handled entirely by the overlay. */
static int pointer(int *x,int *y,int event){
    layout l;
    if(!read_layout(&l)){
        pressed=-1;
        return 0;
    }
    int left=event==1 || event==2;
    if(replay_pending){
        *x=*y=0;
        return left;
    }
    if(keyheld && (fc_key_bits(1)&0x80) && !event){
        *x=press_x;*y=press_y;
        return 0;
    }
    if(!event)pointer_moved(SDL_GetTicksNS());
    SDL_Point mouse={*x,*y};
    /* Compare game coordinates after scaling. An unchanged pointer must
       retain both the highlighted target and the pad's Return action. */
    if(!event && pressed!=REPLAYS && focus>=0 && (key_focus || map_region(focus)) &&
       mouse.x==last_pointer.x && mouse.y==last_pointer.y){
        if(focus==REPLAYS)*x=*y=0;
        else {*x=l.buttons[focus].x;*y=l.buttons[focus].y;}
        return 0;
    }
    last_pointer=mouse;
    key_focus=0;
    fc_pad_menu_focus(0);
    focus=-1;
    /* The fitted host clamps any left side margin to x=0. Avoid expanding
       the leftmost setup arrow into that entire non-interactive strip. */
    for(int i=0;mouse.x && i<ACTIONS;i++){
        if(map_region(i))continue;
        target *t=&l.buttons[i];
        if(!t->enabled || !SDL_PointInRect(&mouse,&t->hit))continue;
        focus=i;
        /* Convert the enlarged target to a hit on its original button. */
        if(i!=MOVIE){
            *x=t->x;*y=t->y;
        }
        break;
    }
    if(mouse.x && focus<0 && !l.custom){
        int id=district_at(&l,mouse);
        if(id>=MAP_FIRST && l.buttons[id].enabled){
            focus=id;
            *x=l.buttons[id].x;*y=l.buttons[id].y;
        }else if(id>=0){
            /* Don't let the PC scan a different button under a locked
               district or a blank corner of the artwork. */
            *x=*y=0;
        }
    }
    if(event==1)pressed=focus;
    int library=pressed==REPLAYS;
    if(focus==REPLAYS || library)*x=*y=0;
    if(!left)return 0;
    if(event==2){
        if(focus==pressed && (library || (l.custom && focus>=REFRESH)))activate(focus,0);
        pressed=-1;
    }
    if(library){
        /* A press at (0,0) plays the rejected sound. Keep the
           shared mouse/pad hold, but own both edges even on a drag away. */
        fc_set_held_key(1,event==1);
        return 1;
    }
    /* The PC button scan uses the last move, ignoring the coordinates
       of a click. Keyboard focus can leave it on a different control. */
    int gx,gy;
    fc_pointer_position(&gx,&gy);
    if(gx!=*x || gy!=*y)fc_pointer_event(0x200,*x,*y);
    return 0;
}
static int wheel(int amount){
    layout l;
    if(!fc_custom_active() || !read_layout(&l) || !l.custom || !fc_custom_count())return 0;
    fc_pad_menu_focus(1);
    int i=fc_custom_index();
    if(amount>0 && i)select_map(i-1);
    if(amount<0 && i+1<fc_custom_count())select_map(i+1);
    return 1;
}
/* Button IDs follow the original callback tables. Navigate each column from
   top to bottom instead, then each player's setup and the Sky Captain level. */
static int column(int id){
    if((id>=NEW_GAME && id<=QUIT_GAME) || id==REPLAYS || id==NETWORK)return 0;
    if(id==LEVEL_DOWN || id==LEVEL_UP)return 3;
    if(id>=EQUIPMENT && id<REFRESH)return 2+(id-EQUIPMENT)/PC_MENU_GEAR_PER_PLAYER;
    return 1;
}
static int precedes(const layout *l,int a,int b,int reverse){
    if(reverse){int swap=a;a=b;b=swap;}
    int group=column(a);
    if(group!=column(b))return group<column(b);
    if(group>=2 && a>=EQUIPMENT && b>=EQUIPMENT){
        /* Finish both arrows for the last weapon before the difficulty
           selector, whose center sits three pixels above the last arrow. */
        int difficulty_a=(a-EQUIPMENT)%PC_MENU_GEAR_PER_PLAYER>=PC_MENU_WEAPON_ARROWS;
        int difficulty_b=(b-EQUIPMENT)%PC_MENU_GEAR_PER_PLAYER>=PC_MENU_WEAPON_ARROWS;
        if(difficulty_a!=difficulty_b)return difficulty_b;
    }
    const target *p=l->buttons+a,*q=l->buttons+b;
    if(p->y!=q->y)return p->y<q->y;
    if(p->x!=q->x)return p->x<q->x;
    return a<b;
}
static int available(const layout *l,int id){
    if(!l->buttons[id].enabled)return 0;
    /* A click on a dim network control still explains local-only play. */
    if(id==NETWORK)return 0;
    if(id==LEVEL_DOWN)return l->level>1;
    if(id==LEVEL_UP)return l->level<l->max || l->wrap;
    return 1;
}
static int neighbour(const layout *l,int from,int reverse){
    int edge=-1,next=-1;
    for(int id=0;id<ACTIONS;id++){
        if(!available(l,id))continue;
        if(edge<0 || precedes(l,id,edge,reverse))edge=id;
        if(from>=0 && precedes(l,from,id,reverse) &&
           (next<0 || precedes(l,id,next,reverse)))next=id;
    }
    return next<0?edge:next;
}
int fc_frontend_key(int scancode,int down,SDL_Keymod modifiers){
    if(replay_pending)return 1;
    /* The browser consumes key releases in its own SDL loop. Open it
       only after the activating Enter or gamepad A is released. */
    if(replay_key && scancode==replay_key){
        if(!down){
            replay_key=0;
            if(fc_frontend_setup() && focus==REPLAYS)activate(REPLAYS,1);
        }
        return 1;
    }
    /* A row confirmation moves focus to Start. SDL repeats from this same
       press must never activate the newly focused control. */
    if(local_confirm && scancode==local_confirm){
        if(!down)local_confirm=0;
        return 1;
    }
    layout l;
    if(!read_layout(&l))return 0;
    int arrow=scancode==SDL_SCANCODE_LEFT || scancode==SDL_SCANCODE_RIGHT;
    int start=scancode==SDL_SCANCODE_EXECUTE;
    int confirm=scancode==SDL_SCANCODE_RETURN || scancode==SDL_SCANCODE_KP_ENTER || start;
    int page=l.custom && (scancode==SDL_SCANCODE_PAGEUP || scancode==SDL_SCANCODE_PAGEDOWN);
    /* A plain press owns its release even if Alt was pressed later.
       The whole chord can be queued before SDL_GetModState is read. */
    if(confirm && (down || scancode!=keyheld) && (modifiers&SDL_KMOD_ALT))return 0;
    if(!arrow && !confirm && !page && scancode!=SDL_SCANCODE_TAB &&
       scancode!=SDL_SCANCODE_UP && scancode!=SDL_SCANCODE_DOWN)return 0;
    if(!down){
        if(scancode==keyheld){
            if(fc_key_bits(1)&0x80)fc_pointer_event(0x202,press_x,press_y);
            keyheld=0;
        }
        return 1;
    }
    if(fc_key_bits(1)&0x80)return 1;
    keyheld=0;
    key_focus=1;
    fc_pad_menu_focus(1);
    if(start){
        if(!l.buttons[START].enabled)return 1;
        focus=START;
        fprintf(stderr,"controller shortcut=start\n");
    }
    if(page){
        int id=scancode==SDL_SCANCODE_PAGEUP?PREV_PAGE:NEXT_PAGE;
        if(l.buttons[id].enabled)activate(id,1);
        return 1;
    }
    int vertical=scancode==SDL_SCANCODE_UP || scancode==SDL_SCANCODE_DOWN;
    if(l.custom && focus>=ROW && vertical){
        int i=first+focus-ROW+(scancode==SDL_SCANCODE_UP?-1:1);
        /* Scroll through pages. Only the ends of the full list transfer
           focus to the controls above and below it. */
        if(i>=0 && i<fc_custom_count()){
            select_map(i);
            return 1;
        }
    }
    if(arrow && l.sky)focus=scancode==SDL_SCANCODE_LEFT?LEVEL_DOWN:LEVEL_UP;
    else if(!confirm){
        int backwards=scancode==SDL_SCANCODE_UP || scancode==SDL_SCANCODE_LEFT ||
                      (scancode==SDL_SCANCODE_TAB && (modifiers&SDL_KMOD_SHIFT));
        int from=focus;
        focus=neighbour(&l,from,backwards);
        /* The catalogue is one control when entered from either side.
           Resume at the chosen mission, even on a later page. */
        if(l.custom && from<ROW && focus>=ROW)select_map(fc_custom_index());
    }
    if(focus<0 || !l.buttons[focus].enabled)return 1;
    if(l.custom && focus>=REFRESH){
        if(confirm){
            activate(focus,1);
            local_confirm=scancode;
        }
        return 1;
    }
    target t=l.buttons[focus];
    fprintf(stderr,"keyboard focus=%d x=%d y=%d column=%d\n",focus,t.x,t.y,column(focus));
    if(focus==REPLAYS){
        fc_pointer_event(0x200,0,0);
        if(confirm)replay_key=scancode;
        return 1;
    }
    /* Do not warp the real pointer. Hover and activation use the
       selected action even if SDL has no pointer or the last motion drifted. */
    fc_pointer_event(0x200,t.x,t.y);
    if(confirm || (arrow && l.sky)){
        keyheld=scancode;
        press_x=t.x;press_y=t.y;
        fc_pointer_event(0x201,press_x,press_y);
    }
    return 1;
}

/* Original stroke drawings in an 8x8 design grid, using the wide,
 * squared-off forms of the menu. Rasterize at the drawable scale so letters
 * need neither a replacement art pack nor an installed Windows font. */
static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-./'<>_+?!()[]#&,=@~$%^{};`";
static const char *const paths[]={
 "08305088 1666","080070818374047485877808","801001071888","08006082866808",
 "80000888 0464","800008 0464","801001071878878454","0008 8088 0484",
 "2060 4048 2868","8087781807","0008 0480 2488","000888",
 "0800448088","08008880","107081877818070110","08007081837404",
 "107081877818070110 5588","08007081837404 4488","80100103147485877808",
 "0080 4048","000718788780","00385880","0018447880",
 "0088 0880","004480 4448","00800888",
 "107081877818070110","124048","01107081837414050888","0080547485877808",
 "600585 6068","8000047485877808","80100107187887857404","008028",
 "107081837414030110 1405071878878574","8474140301107081877808",
 "1464","4748","0880","4032","700478","108418",
 "0888","044484 4048","0110708182734445 4748","4045 4748",
 "60222668","20626628","60202868","20606828","3038 6068 0383 0686",
 "887638212030506163170738586683","474837","0282 0686",
 "8778180701107081773726326266","052343655383","81100103148485877808 4048",
 "0010110100 0880 7787887877","044084","60404324454868","20404364454828","4243 464837","2110"
};
_Static_assert(sizeof paths/sizeof *paths==sizeof alphabet-1,"stroke table");
static struct {
    SDL_Renderer *renderer;
    SDL_Texture *font;
    int cell;
    SDL_Rect fit;
} video;
static float distance2(char x,char y,char u,char v,float px,float py){
    float dx=u-x,dy=v-y;
    px-=x-'0';py-=y-'0';
    float t=(px*dx+py*dy)/(dx*dx+dy*dy);
    t=fminf(1,fmaxf(0,t));px-=dx*t;py-=dy*t;
    return px*px+py*py;
}
static int letters(SDL_Renderer *r,const SDL_Rect *fit){
    video.fit=*fit;
    int cell=(fit->h*11+240)/480;
    if(cell<10)cell=10;
    if(cell>96)cell=96;
    if(video.font && video.renderer==r && video.cell==cell)return 1;
    SDL_Surface *s=SDL_CreateSurface(cell*10,cell*((sizeof paths/sizeof *paths+9)/10),SDL_PIXELFORMAT_ARGB8888);
    if(!s)return 0;
    float unit=cell/11.f;
    for(unsigned c=0;c<sizeof paths/sizeof *paths;c++){
        for(int y=0;y<cell;y++){
            Uint32 *row=(Uint32*)((Uint8*)s->pixels+(y+cell*(c/10))*s->pitch)+cell*(c%10);
            for(int x=0;x<cell;x++){
                float best=100;
                for(const char *p=paths[c];p[0] && p[1];){
                    if(*p==' '){p++;continue;}
                    if(p[2] && p[2]!=' ' && (p[0]!=p[2] || p[1]!=p[3])){
                        float d=distance2(p[0],p[1],p[2],p[3],(x+.5f)/unit-1.5f,(y+.5f)/unit-1.5f);
                        if(d<best)best=d;
                    }
                    p+=2;
                }
                float cover=.5f+(.62f-sqrtf(best))*unit;
                row[x]=0x00ffffffu|((Uint32)(255*fminf(1,fmaxf(0,cover)))<<24);
            }
        }
    }
    SDL_Texture *font=SDL_CreateTextureFromSurface(r,s);
    SDL_DestroySurface(s);
    if(!font)return 0;
    SDL_SetTextureScaleMode(font,SDL_SCALEMODE_LINEAR);
    SDL_SetTextureBlendMode(font,SDL_BLENDMODE_BLEND);
    if(video.font && video.renderer==r)SDL_DestroyTexture(video.font);
    video.font=font;video.renderer=r;video.cell=cell;
    return 1;
}
static int xpixel(int x){return video.fit.x+fc_menu_edge(x,640,video.fit.w);}
static int ypixel(int y){return video.fit.y+fc_menu_edge(y,480,video.fit.h);}
static SDL_FRect area(int x,int y,int w,int h){
    int x0=xpixel(x),y0=ypixel(y);
    return (SDL_FRect){x0,y0,xpixel(x+w)-x0,ypixel(y+h)-y0};
}
static void ink(unsigned color){
    SDL_SetRenderDrawColor(video.renderer,color>>16,color>>8,color,255);
}
static void fill(int x,int y,int w,int h,unsigned color){
    SDL_FRect a=area(x,y,w,h);
    ink(color);
    SDL_RenderFillRect(video.renderer,&a);
}
static void label(int x,int cy,int width,int h,int centered,const char *name,unsigned color){
    int count=(int)strlen(name);
    if(!count)return;
    SDL_SetTextureColorMod(video.font,color>>16,color>>8,color);
    int cell=video.cell;
    float step=fminf(width/(float)count,h*1.25f)*video.fit.w/640;
    float origin=xpixel(x)-(centered?count*step/2:0);
    int height=(int)lround(h*video.fit.h/480.0*1.2);
    for(int i=0;i<count;i++){
        const char *p=strchr(alphabet,name[i]);
        if(!p)continue;
        int n=(int)(p-alphabet);
        SDL_FRect src={(n%10)*cell,(n/10)*cell,cell,cell};
        SDL_FRect dst={(int)lround(origin+i*step),ypixel(cy)-height/2,(int)lround(step),height};
        SDL_RenderTexture(video.renderer,video.font,&src,&dst);
    }
}
enum { WHITE=0xd6e8ff,BLUE=0x70bfff,GOLD=0xffbf32,MUTED=0x6a7894,DARK=0x01031b,
       AMBER_TEXT=0xffedc4 };
/* Keep the selected artwork green. Its inner contour alone turns gold.
   A different district previews in amber with the original shading. */
static uint32_t district_color(const district *d,int x,int y,int selected){
    unsigned g=district_ink(d,x,y);
    if(!g)return 0;
    if(!district_ink(d,x-1,y) || !district_ink(d,x+1,y) ||
       !district_ink(d,x,y-1) || !district_ink(d,x,y+1))return 0xff000000u|GOLD;
    if(selected)return 0;
    return 0xff000000u | ((85+5*g)<<16) | ((21+4*g)<<8) | g;
}
static int highlight_district(const layout *l,int id){
    static SDL_Renderer *renderer;
    static SDL_Texture *texture;
    static uint32_t marker,panel;
    static int held;
    uint32_t image=l->markers[id-MAP_FIRST];
    int selected=id==MAP_FIRST+l->map;
    /* Venice Beach shares a marker between two different backgrounds. */
    if(!texture || renderer!=video.renderer || image!=marker || panel!=l->panel || selected!=held){
        district d;
        if(!district_art(l,id,&d))return 0;
        SDL_Surface *s=SDL_CreateSurface(d.marker.w,d.marker.h,SDL_PIXELFORMAT_ARGB8888);
        if(!s)return 0;
        for(int y=0;y<s->h;y++){
            uint32_t *row=(uint32_t *)((uint8_t *)s->pixels+y*s->pitch);
            for(int x=0;x<s->w;x++)row[x]=district_color(&d,x,y,selected);
        }
        if(texture && renderer==video.renderer)SDL_DestroyTexture(texture);
        renderer=video.renderer;marker=image;panel=l->panel;held=selected;
        texture=SDL_CreateTextureFromSurface(renderer,s);
        SDL_DestroySurface(s);
        if(!texture)return 0;
        SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_NEAREST);
    }
    SDL_Rect b=l->buttons[id].hit;
    SDL_FRect dst=area(b.x,b.y,b.w,b.h);
    return SDL_RenderTexture(renderer,texture,NULL,&dst);
}
static void pill_background(SDL_FRect a,int selected,int muted){
    float rad=a.h*.5f;
    /* Inset highlight, double rim and dark enamel center. */
    for(int i=0;i<a.h;i++){
        float y=fabsf((i+.5f)-rad),edge=rad-y;
        int cap=(int)(rad-sqrtf(rad*rad-y*y));
        float w=rad/7;
        unsigned rim=muted?0x283963:selected?0xffbe1e:0x1467ff;
        unsigned shade=(unsigned)(y*y/(rad*rad)*55);
        ink(rim);
        SDL_RenderLine(video.renderer,a.x+cap,a.y+i,a.x+a.w-cap-1,a.y+i);
        if(edge>w){
            int d=(int)(rad-sqrtf((rad-w)*(rad-w)-y*y)+.5f);
            ink(selected?0x251000+shade*0x020100:0x020624+shade*0x000103);
            SDL_RenderLine(video.renderer,a.x+d,a.y+i,a.x+a.w-d-1,a.y+i);
        }
    }
}
static void pill(int id,const target *b,const char *name,int width){
    if(!b->visible)return;
    int selected=id==focus;
    int muted=!selected && (!b->enabled || id==NETWORK);
    pill_background(area(b->x-width/2,b->y-9,width,18),selected,muted);
    label(b->x,b->y,width-17,9,1,name,muted?MUTED:selected?AMBER_TEXT:WHITE);
}
static void frame(const target *t){
    SDL_FRect a=area(t->hit.x,t->hit.y,t->hit.w,t->hit.h);
    int line=video.fit.h/360;
    ink(GOLD);
    do {
        SDL_RenderRect(video.renderer,&a);
        a.x++;a.y++;a.w-=2;a.h-=2;
    } while(--line>0);
}
static int wide_label(int row,int n,SDL_FRect rect,unsigned color){
    static struct cached {
        SDL_Renderer *renderer;
        SDL_Texture *texture;
        wchar_t name[260];
        int width,height;
    } rows[PAGE_SIZE];
    struct cached *c=rows+row;
    const wchar_t *name=fc_custom_filename(n);
    if(!name || wcslen(name)>=sizeof c->name/sizeof *c->name)return 0;
    if(c->renderer!=video.renderer || rect.w!=c->width || rect.h!=c->height || wcscmp(c->name,name)){
        if(c->texture && c->renderer==video.renderer)SDL_DestroyTexture(c->texture);
        *c=(struct cached){.renderer=video.renderer,.width=rect.w,.height=rect.h};
        wcscpy(c->name,name);
        SDL_Surface *s=SDL_CreateSurface(rect.w,rect.h,SDL_PIXELFORMAT_ARGB8888);
        if(s && s->pitch==rect.w*4 && fc_custom_mask(n,rect.w,rect.h,s->pixels))
            c->texture=SDL_CreateTextureFromSurface(video.renderer,s);
        if(s)SDL_DestroySurface(s);
    }
    if(!c->texture)return 0;
    SDL_SetTextureBlendMode(c->texture,SDL_BLENDMODE_BLEND);
    SDL_SetTextureColorMod(c->texture,color>>16,color>>8,color);
    return SDL_RenderTexture(video.renderer,c->texture,NULL,&rect);
}
/* Fit the original map recess. Keep the Start and equipment rows at
   their PC coordinates in both menu appearances. */
static void catalogue(const layout *l){
    int total=fc_custom_count(),selected=fc_custom_index();
    const char *status=fc_custom_status();
    fill(296,95,232,192,0x1097ef);
    fill(298,97,228,188,0x01071a);
    if(!total){
        label(412,150,208,9,1,status?status:"NO CUSTOM MISSIONS YET.",BLUE);
        label(412,186,194,8,1,"ADD PC PA MAPS TO",WHITE);
        label(412,204,213,9,1,"MODS/CUSTOM_MISSIONS",GOLD);
        label(412,231,200,8,1,"THEN CHOOSE REFRESH",WHITE);
    }
    for(int i=0;i<PAGE_SIZE && i+first<total;i++){
        const target *row=&l->buttons[ROW+i];
        int n=i+first,y=row->y,x=row->hit.x+12,width=row->hit.w-24;
        int picked=n==selected,hot=focus==ROW+i;
        /* Orange follows the map Start will load. A pointer over a different
           row previews it in blue until the player selects it. */
        if(hot)pill_background(area(row->hit.x,y-10,row->hit.w,20),picked,0);
        const char *name=fc_custom_name(n);
        unsigned colour=picked?(hot?AMBER_TEXT:GOLD):(hot?WHITE:BLUE);
        if(strchr(name,'?') && wide_label(i,n,area(x,y-8,width,16),colour))continue;
        size_t length=strlen(name);
        if(length>28){
            /* Keep filenames that differ in the middle distinguishable,
               including the dotted version at the end of long names. */
            char top[29],bottom[29];
            size_t split=length>56?28:(length+1)/2;
            int best=7;
            for(size_t j=length-28;j<=28;j++){
                int distance=abs((int)j-(int)(length/2));
                if(name[j]==' ' && distance<best){split=j;best=distance;}
            }
            memcpy(top,name,split);
            top[split]=0;
            const char *rest=name+split;
            if(*rest==' ')rest++;
            if(strlen(rest)>28){
                snprintf(bottom,sizeof bottom,"%.12s...%s",rest,name+length-13);
                rest=bottom;
            }
            label(x,y-5,width,7,0,top,colour);
            label(x,y+4,width,7,0,rest,colour);
            continue;
        }
        label(x,y,width,9,0,name,colour);
    }
    /* Empty lists already show the folder status above the instructions.
       A single page only needs a footer when some files were skipped. */
    if(total>PAGE_SIZE || (total && status))fill(302,251,220,1,0x1058aa);
    if(total>PAGE_SIZE){
        for(int i=PREV_PAGE;i<=NEXT_PAGE;i++){
            const target *p=l->buttons+i;
            label(p->x,p->y,18,11,1,i==PREV_PAGE?"<":">",focus==i?GOLD:p->enabled?BLUE:MUTED);
        }
        char page[48];
        snprintf(page,sizeof page,"PAGE %d / %d",first/PAGE_SIZE+1,(total+PAGE_SIZE-1)/PAGE_SIZE);
        label(412,270,142,8,1,page,WHITE);
    }else if(total && status)label(412,270,201,8,1,status,BLUE);
    pill(REFRESH,l->buttons+REFRESH,"REFRESH",118);
}
/* Weapon arrows update the live icon and card together. The saved
   loadout can still describe the previous launch. */
static const char *weapon_caption(int player,int row){
    static const char *names[][5]={
        {"POWERED MINI-GUN","FLAMETHROWER","GATLING LASER","ELECTRIC GUN","RIOT SHIELD"},
        {"HELL FIRE 2000","CONCUSSION BEAM","HYPER VELOCITY ROCKET","FUSION TORPEDO","K-9 DRONE"},
        {"MORTAR LAUNCHER","POP-UP MINES","PLASMA FLARE","SHOCKWAVE GENERATOR","GRENADE LAUNCHER"}};
    unsigned choice=fc_get_u16(pc_menu_weapon_icon(player,row)+PC_MENU_ROW_CHOICE);
    return choice<SDL_arraysize(names[row])?names[row][choice]:NULL;
}
static const char *difficulty_caption(int player){
    static const char *names[]={"HARD","NORMAL","EASY"};
    uint32_t row=player?PC_MENU_DIFFICULTY_P2:PC_MENU_DIFFICULTY_P1;
    unsigned choice=fc_get_u16(row+PC_MENU_ROW_CHOICE);
    return choice<SDL_arraysize(names)?names[choice]:NULL;
}
static void equipment(int player){
    const char *difficulty=difficulty_caption(player);
    if(difficulty){
        fill(18+326*player,456,65,16,DARK);
        label(50+326*player,464,61,9,1,difficulty,WHITE);
    }
    int x=176+326*player;
    for(int row=0;row<3;row++){
        const char *name=weapon_caption(player,row);
        if(!name)continue;
        int y=331+row*49;
        fill(x,y,136,12,DARK);
        fill(x,y+12,76,26,DARK);
        label(x+1,y+6,133,8,0,name,WHITE);
        label(x+1,y+18,69,7,0,"FIRING RATE",BLUE);
        label(x+1,y+30,69,7,0,"DAMAGE",BLUE);
    }
}
static void setup(const layout *l){
    fill(286,40,164,14,DARK);
    fill(286,70,164,14,DARK);
    label(291,47,157,9,0,l->custom?"CUSTOM":l->campaign?"CRIME WAR":"PRECINCT ASSAULT",WHITE);
    label(291,77,157,9,0,l->two?"2 PLAYER":"1 PLAYER",WHITE);
    const char *name=fc_district_label(l->campaign,l->map);
    char line[52];
    snprintf(line,sizeof line,"%s",name);
    if(l->sky)snprintf(line,sizeof line,"%s  /  LEVEL %d",name,l->level);
    if(!(fc_get_u8(pc_menu_sidebar(l->campaign)+PC_MENU_ROW_FLAGS)&4)){
        fill(305,255,86,11,0x000418);
        label(307,260,83,7,0,"COMPLETED",BLUE);
    }
    fill(300,268,221,16,0x000418);
    label(305,276,214,9,0,line,0x49c7ff);
    equipment(0);
    if(l->two)equipment(1);
    if(l->sky){
        fill(327,327,307,18,DARK);
        label(333,336,122,9,0,"SKY CAPTAIN",WHITE);
        if(l->max>1)snprintf(line,sizeof line,"LEVELS 1 - %d",l->max);
        else strcpy(line,"LEVEL 1 ONLY");
        label(470,336,151,8,0,line,BLUE);
        fill(324,452,111,24,DARK);
        snprintf(line,sizeof line,"LEVEL %d",l->level);
        label(379,464,56,9,1,line,GOLD);
        label(335,464,14,11,1,"<",focus==LEVEL_DOWN?GOLD:available(l,LEVEL_DOWN)?BLUE:MUTED);
        label(423,464,14,11,1,">",focus==LEVEL_UP?GOLD:available(l,LEVEL_UP)?BLUE:MUTED);
    }
}
static void extend(SDL_Texture *tex,int width){
    /* Repeat a narrow untouched strip of the PC brushed panel between the
     * controls and the handles. Keep both handles at their authored aspect. */
    int gap=video.fit.x;
    if(gap<1)return;
    SDL_FRect source={245,0,26,324};
    for(int side=0;side<2;side++){
        int outer=side?width-video.fit.x-video.fit.w:gap;
        int left=xpixel(581);
        int w=xpixel(59)-gap;
        SDL_FRect dest={side?width-w:0,video.fit.y,w,ypixel(324)-video.fit.y};
        SDL_FRect handle={side?581:0,0,59,324};
        SDL_RenderTexture(video.renderer,tex,&handle,&dest);
        int start=side?left:w, stripe=xpixel(26)-gap;
        for(int x=start;x<start+outer;x+=stripe){
            int span=SDL_min(stripe,start+outer-x);
            SDL_FRect strip={x,dest.y,span,dest.h};
            SDL_RenderTexture(video.renderer,tex,&source,&strip);
        }
        /* The original lower panel is split into two independently
         * animated layouts. Extend only the surrounding blue metal. */
        int bottom=side?width-outer:0;
        SDL_FRect metal={245,0,26,156};
        for(int x=bottom;x<bottom+outer;x+=stripe){
            SDL_FRect strip={x,ypixel(324),SDL_min(stripe,bottom+outer-x),ypixel(480)-ypixel(324)};
            SDL_RenderTexture(video.renderer,tex,&metal,&strip);
        }
    }
}
static void shade_grips(int width){
    /* A dialog already tints the complete background. Apply that same
       shade to just the grips in the unobstructed menu. */
    SDL_Renderer *r=video.renderer;
    int w=xpixel(59)-video.fit.x, h=ypixel(324)-video.fit.y;
    SDL_FRect grips[]={{0,video.fit.y,w,h},{width-w,video.fit.y,w,h}};
    SDL_BlendMode blend;
    if(!SDL_GetRenderDrawBlendMode(r,&blend))return;
    unsigned c=FC_PANEL_SHADE;
    SDL_SetRenderDrawColor(r,(c>>16)&255,(c>>8)&255,c&255,c>>24);
    if(SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND))
        SDL_RenderFillRects(r,grips,2);
    SDL_SetRenderDrawBlendMode(r,blend);
}
static void capture(SDL_Renderer *renderer,int w,int h,const layout *l){
    static unsigned serial;
    static int prior=-2;
    static unsigned last;
    unsigned ms=SDL_GetTicks();
    if(!captures || serial>=40 || (focus==prior && ms-last<650))return;
    prior=focus;last=ms;
    char path[2048];
    snprintf(path,sizeof path,"%s/menu-%03u.bmp",captures,serial);
    SDL_Surface *s=SDL_RenderReadPixels(renderer,NULL);
    if(s && SDL_SaveBMP(s,path))
        fprintf(stderr,"menu shot=%03u size=%dx%d focus=%d campaign=%d map=%d level=%d available=%d two=%d\n",
            serial,w,h,focus,l->campaign,l->map,l->level,l->max,l->two);
    if(s)SDL_DestroySurface(s);
    serial++;
}
static int paint(SDL_Renderer *r,SDL_Texture *tex,const SDL_Rect *fit,int w,int h){
    int backdrop=fc_panel_active();
    if(!backdrop && motion.interval)setup_paint_started(SDL_GetTicksNS());
    /* Start publishes the full loading bitmap before it clears the
       menu flag. Use the bitmap itself to recognize that transition.
       Keep the menu labels, focus ring and widescreen trim off this frame. */
    if(fc_get_u32(MAIN_MENU_BITMAP)){
        /* Before the first menu the shared bitmap slot holds Legal_E.
           Keep the original text at its fitted size. Mirroring the
           bright type into the margins creates a distracting glow. */
        if(!backdrop && !video.fit.w && r && (fit->w<w || fit->h<h)){
            Uint8 red,green,blue,alpha;
            SDL_GetRenderDrawColor(r,&red,&green,&blue,&alpha);
            SDL_SetRenderDrawColor(r,0,0,0,255);
            SDL_FRect edges[]={{0,0,fit->x,h},{fit->x+fit->w,0,w-fit->x-fit->w,h},
                              {0,0,w,fit->y},{0,fit->y+fit->h,w,h-fit->y-fit->h}};
            SDL_RenderFillRects(r,edges,4);
            SDL_SetRenderDrawColor(r,red,green,blue,alpha);
        }
        return 0;
    }
    layout l;
    if(!menu_layout(&l,backdrop?MENU_BACKDROP:MENU_INPUT) ||
       !fc_mainmenu_fits(fit->w,fit->h) || !r || !tex)return 0;
    video.fit=*fit;
    Uint8 red,green,blue,alpha;
    SDL_GetRenderDrawColor(r,&red,&green,&blue,&alpha);
    int updated=letters(r,fit);
    /* A failed font upload leaves the PC's original Host Game label. */
    if(!backdrop)labels_unavailable=!updated;
    video.renderer=r;
    if(updated){
        extend(tex,w);
        if(!backdrop)shade_grips(w);
        static const char *names[]={"START","MAP","MODE","NEW GAME","LOAD GAME","SAVE GAME",
            "PREFERENCES","HELP","QUIT",NULL,NULL,"BRIEFING","REPLAYS","NETWORK"};
        for(unsigned i=0;i<sizeof names/sizeof *names;i++)
            if(names[i])pill((int)i,&l.buttons[i],names[i],i==START || i==BRIEFING?118:i==MAP || i==MODE?68:168);
        setup(&l);
    }
    if(l.custom && updated)catalogue(&l);
    int custom_pill=l.custom && updated && (focus==REFRESH || focus>=ROW);
    if(map_region(focus)){
        if(!highlight_district(&l,focus))frame(&l.buttons[focus]);
    }else if(focus>=0 && !custom_pill && (!updated || focus==LEVEL_DOWN || focus==LEVEL_UP || focus>=MOVIE)){
        target selected=l.buttons[focus];
        if(focus==LEVEL_DOWN || focus==LEVEL_UP)
            selected.hit=(SDL_Rect){selected.x-11,selected.y-10,22,20};
        frame(&selected);
    }
    SDL_SetRenderDrawColor(r,red,green,blue,alpha);
    if(!backdrop){
        displayed_focus=focus;
        capture(r,w,h,&l);
    }
    return !backdrop || updated;
}
int fc_mainmenu_modal(SDL_Renderer *r,SDL_Texture *tex,const SDL_Rect *fit,int w,int h){
    if(!fc_panel_active())return 0;
    int extended=paint(r,tex,fit,w,h);
    fc_panel_paint(r,fit,extended?w:0);
    return 1;
}
void fc_mainmenu_init(const char *logs){
    const char *shots=SDL_getenv("OPENFC_MENU_SHOTS");
    captures=logs && shots && !strcmp(shots,"1")?logs:NULL;
    fc_screen_player.paint=paint;
    fc_screen_player.mouse=pointer;
    fc_screen_player.wheel=wheel;
}
