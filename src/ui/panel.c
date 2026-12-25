#include <math.h>
#include <limits.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include "platform/game_window.h"
#include <SDL3/SDL.h>
#include "win32hle.h"
#include "panel.h"
#include "input/pad.h"
#include "rendering/scene.h"
#include "platform/display_mode.h"
#include "platform/window_mode.h"
#include "rendering/opengl/texture_mode.h"
#include "rendering/opengl/appearance.h"
#include "replay/replay_note.h"

/* A small fixed-width display face. No installed fonts, font server,
   resource extraction or new dependencies on the gaming PC. */
static const unsigned char glyphs[][7]={
    {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{15,16,16,16,16,16,15},
    {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
    {15,16,16,23,17,17,15},{17,17,17,31,17,17,17},{31,4,4,4,4,4,31},
    {7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17},{17,25,25,21,19,19,17},{14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
    {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
    {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
    {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14},{0,0,0,0,0,0,0},{0,0,0,31,0,0,0},
    {0,0,0,0,0,12,12},{0,12,12,0,12,12,0},{14,17,1,2,4,0,4},
    {1,1,2,4,8,16,16},{4,4,4,4,4,0,4},{0,0,0,0,12,12,8},
    {0,2,4,8,4,2,0},{0,8,4,2,4,8,0},{4,4,0,0,0,0,0},{25,25,2,4,8,19,19},
    {0,4,4,31,4,4,0},{0,0,0,0,0,0,31},{4,4,4,4,4,4,4}
};
static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -.:?/!,<>'%+_|";
_Static_assert(sizeof alphabet-1 == sizeof glyphs/sizeof glyphs[0],"font mismatch");

static fc_panel *active;
static int (*drive_panel)(void);
static const char *captures;
static int scripted, painted, top, row_y, sequence, body_rows;
static int row_step=32, button_radius=12;
static int capture_requested;
int fc_panel_active(void){return active!=NULL;}
/* Composite keyboards can have an idle gamepad interface. Only an
   actual press changes the hints. Ignore pointer drift and releases. */
static int panel_pad_hints;
static int panel_hint_change(const SDL_Event *e){
    if(e->type!=SDL_EVENT_KEY_DOWN && e->type!=SDL_EVENT_MOUSE_BUTTON_DOWN)return 0;
    if(e->type==SDL_EVENT_KEY_DOWN && e->key.repeat)return 0;
    int was=panel_pad_hints;
    panel_pad_hints=fc_pad_sent_press(e);
    return was!=panel_pad_hints;
}
/* Modal panels read SDL events before the window pump can see them.
   Use the modifier on this press. Alt may be released by the next poll. */
static int panel_alt_shortcut(const SDL_KeyboardEvent *key){
    SDL_Scancode code=key->scancode;
    return (key->mod&SDL_KMOD_ALT) &&
           (code==SDL_SCANCODE_TAB || code==SDL_SCANCODE_RETURN || code==SDL_SCANCODE_KP_ENTER);
}
/* A panel can consume both sides of a focus change. Complete the same
   ordered cleanup as the window pump before handing back fresh input. */
extern int (*fc_input_filter)(const SDL_Event *,int);
static int panel_wait_ms(SDL_Event *event,int ms){
    if(!SDL_WaitEventTimeout(event,ms) || !fc_game_event(event))return 0;
    if(fc_is_window_event(event->type) && fc_input_filter)fc_input_filter(event,0);
    return 1;
}
static int panel_wait(SDL_Event *event){return panel_wait_ms(event,12);}
void fc_panel_init(int interactive_probe,int (*pump)(void),const char *logs){
    panel_pad_hints=0;
    scripted=interactive_probe;
    drive_panel=pump;
    captures=logs;
}
/* Use the panel's original half-unit design grid for placement only.
   Draw straight into the fitted output. Keep one glyph sheet and the last
   frame decoration, including the controller shell where appropriate. */
enum { PANEL_W=1280, PANEL_H=960, BORDER_GUIDE=-1, BORDER_PAD=-2 };
static struct {
    SDL_Renderer *renderer;
    SDL_Rect fit;
    SDL_Texture *font,*art;
    int design,failed;
} ui;
void fc_panel_close(void){
    if(ui.art)SDL_DestroyTexture(ui.art);
    if(ui.font)SDL_DestroyTexture(ui.font);
    SDL_zero(ui);
}
static SDL_FRect area(int x,int y,int w,int h){
    const SDL_Rect *fit=&ui.fit;
    int left=fc_menu_edge(x,PANEL_W,fit->w),right=fc_menu_edge(x+w,PANEL_W,fit->w);
    int top_edge=fc_menu_edge(y,PANEL_H,fit->h),bottom=fc_menu_edge(y+h,PANEL_H,fit->h);
    return (SDL_FRect){fit->x+left,fit->y+top_edge,right-left,bottom-top_edge};
}
static void rect(int x,int y,int w,int h,uint32_t color) {
    SDL_FRect box=area(x,y,w,h);
    if(box.w>0 && box.h>0 &&
       (!SDL_SetRenderDrawColor(ui.renderer,color>>16,color>>8,color,color>>24) ||
        !SDL_RenderFillRect(ui.renderer,&box)))ui.failed=1;
}
static SDL_Texture *letter_sheet(SDL_Renderer *r){
    SDL_Surface *sheet=SDL_CreateSurface(5*SDL_arraysize(glyphs),7,SDL_PIXELFORMAT_ARGB8888);
    if(!sheet)return NULL;
    for(int y=0;y<7;y++){
        Uint32 *row=(Uint32 *)((Uint8 *)sheet->pixels+y*sheet->pitch);
        for(unsigned i=0;i<SDL_arraysize(glyphs);i++)for(int x=0;x<5;x++)
            row[i*5+x]=(glyphs[i][y]&(16>>x))?0xffffffff:0;
    }
    SDL_Texture *letters=SDL_CreateTextureFromSurface(r,sheet);
    SDL_DestroySurface(sheet);
    if(letters && (!SDL_SetTextureBlendMode(letters,SDL_BLENDMODE_BLEND) ||
                   !SDL_SetTextureScaleMode(letters,SDL_SCALEMODE_NEAREST))){
        SDL_DestroyTexture(letters);
        return NULL;
    }
    return letters;
}
static void text_at(int cx,int cy,const char *s,int scale,int step,int max,uint32_t color){
    int n=(int)strlen(s);
    if(n>max) n=max;
    int x=cx-(n*step-scale)/2,y=cy-7*scale/2;
    if(!SDL_SetTextureColorMod(ui.font,color>>16,color>>8,color))ui.failed=1;
    for(int i=0;i<n;i++,x+=step) {
        const char *g=strchr(alphabet,toupper((unsigned char)s[i]));
        if(!g || *g==' ')continue;
        SDL_FRect src={5*(g-alphabet),0,5,7},dst=area(x,y,5*scale,7*scale);
        if(!SDL_RenderTexture(ui.renderer,ui.font,&src,&dst))ui.failed=1;
    }
}
static void border(int design);
static void label(int cy,const char *s,int scale,int step,int max,uint32_t color){
    text_at(640,2*cy,s,scale,step,max,color);
}
/* Lay out the page from its fixed labels and the widest possible value.
 * The current choice never changes the column positions or letter spacing. */
typedef struct {
    const fc_panel_values *values;
    int step,names,cells,name,left,center,right;
} setting_columns;
static setting_columns columns;
static setting_columns setting_layout(const fc_panel *p,const fc_panel_values *values){
    if(!values)return (setting_columns){0};
    int longest=0;
    for(int i=0;i<p->rows;i++)if(values->row[i]){
        int n=(int)strlen(p->labels[i]);
        if(n>longest)longest=n;
    }
    /* A 680 pixel button fits 36 cells including the two arrows and
       three gaps in NAME < VALUE >. Leave room at both ends. */
    int names=SDL_min(longest,17),cells=SDL_clamp(values->cells,1,14);
    int total=names+cells+5,step=total<=32?20:18;
    int right=640+(total-1)*step/2,left=right-(cells+3)*step;
    return (setting_columns){values,step,names,cells,
        left-(names+3)*step/2,left,(left+right)/2,right};
}
static const char *setting_value(int row){
    return columns.values?columns.values->row[row]:NULL;
}
static void choice_check(int x,int y){
    for(int i=0;i<4;i++)rect(x+3*i,y-2+3*i,4,4,0xffffbf37);
    for(int i=1;i<=6;i++)rect(x+9+3*i,y+7-3*i,4,4,0xffffbf37);
}
static void button(int y,int row){
    int selected=row==active->focus,disabled=(active->inactive>>row)&1;
    const char *s=active->labels[row],*value=setting_value(row);
    uint32_t line=disabled?0xff263759:selected?0xfffebf13:0xff137aff;
    int half=2*button_radius;
    for(int j=-half;j<=half;j++){
        int d=abs(j),cut=d>13?d-13:0;
        uint32_t fill=disabled?0xff08112a:selected?0xff291800:0xff010925;
        uint32_t glow=disabled?0:selected?0x040300:0x000106;
        rect(300+cut,2*y+j,680-2*cut,1,line);
        if(d<=half-2) rect(302+cut,2*y+j,676-2*cut,1,fill+glow*(d*d/26));
    }
    uint32_t ink=disabled?0xff65789e:selected?0xffffefb8:0xffd2e3ff;
    if(!value){
        label(y,s,3,strlen(s)>32?18:20,36,ink);
        /* The focus follows the pointer. The check stays on the saved
           choice in this draft until the player accepts another one. */
        if(columns.values && columns.values->page==FC_SETTINGS_PICKER && row==columns.values->selected)
            choice_check(326,2*y);
        return;
    }
    text_at(columns.name,2*y,s,3,columns.step,columns.names,ink);
    text_at(columns.left,2*y,"<",3,columns.step,1,ink);
    text_at(columns.center,2*y,value,3,columns.step,columns.cells,ink);
    text_at(columns.right,2*y,">",3,columns.step,1,ink);
}
#include "controls_view.h"
#include "settings_view.h"
#include "replay_view.h"
#include "pc_guide.h"
static void decorate(int design){
    if(design==BORDER_PAD || design==BORDER_GUIDE){
        control_border();
        if(design==BORDER_PAD)controller_shell();
        return;
    }
    const int bottom=960-top*2;
    for(int y=top*2;y<bottom;y++){
        int d=y-top*2;
        if(bottom-y-1<d) d=bottom-y-1;
        int inset=d<24?24-d:0;
        rect(198+inset,y,884-2*inset,1,d<2?0xff4b9aff:0xff103780);
        if(d>=5) rect(203+inset,y,874-2*inset,1,
                      (y&3)==0?0xff0a1940:0xff071333);
    }
    for(int i=0;i<5;i++) rect(232+13*i,top*2+32,8,20,0xff207de9+i*0x010b01);
    rect(306,top*2+41,94,2,0xff207de9);
    rect(880,top*2+41,168,2,0xff207de9);
}
/* Keep the static metal and pad body at 1:1 output resolution. Changes
   of focus, meter readings and text leave this texture alone. If a render
   target is unavailable, the same primitives can draw to the window. */
static void border(int design){
    SDL_Renderer *r=ui.renderer;
    SDL_Rect fit=ui.fit;
    if(!ui.art || design!=ui.design){
        if(!ui.art)
            ui.art=SDL_CreateTexture(r,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_TARGET,fit.w,fit.h);
        SDL_Texture *previous=SDL_GetRenderTarget(r);
        if(!ui.art || !SDL_SetTextureBlendMode(ui.art,SDL_BLENDMODE_BLEND) ||
           !SDL_SetRenderTarget(r,ui.art)){
            if(ui.art)SDL_DestroyTexture(ui.art);
            ui.art=NULL;
            decorate(design);
            return;
        }
        ui.fit.x=ui.fit.y=0;
        if(!SDL_SetRenderDrawColor(r,0,0,0,0) || !SDL_RenderClear(r))ui.failed=1;
        decorate(design);
        ui.fit=fit;
        if(!SDL_SetRenderTarget(r,previous))ui.failed=1;
        if(ui.failed){
            SDL_DestroyTexture(ui.art);
            ui.art=NULL;
            return;
        }
        ui.design=design;
    }
    SDL_FRect dst;
    SDL_RectToFRect(&fit,&dst);
    if(!SDL_RenderTexture(r,ui.art,NULL,&dst))ui.failed=1;
}
static void paint(void){
    if(active==&pc_guide){paint_pc_guide(fc_pad_connected());return;}
    if(control_page){paint_controls(active,control_page);return;}
    if(columns.values)switch(columns.values->page){
    case FC_SETTINGS_HOME:paint_preferences(active,columns.values);return;
    case FC_SETTINGS_DISPLAY:paint_display(active,columns.values->display);return;
    case FC_SETTINGS_REPLAY:paint_replay(active,columns.values->replay);return;
    case FC_SETTINGS_AUDIO:paint_audio(active,columns.values->audio);return;
    default:break;
    }
    const int bottom=PANEL_H-top*2;
    border(top);
    label(top+21,active->title,3,22,21,0xff8adfff);
    const char *line=active->body;
    for(int i=0;i<body_rows;i++){
        int heading=*line==FC_PANEL_HEADING[0];
        if(heading)line++;
        size_t length=strcspn(line,"\n");
        char part[56];
        snprintf(part,sizeof part,"%.*s",(int)length,line);
        int highlight=heading || !strncmp(part,"RESTART REQUIRED",16) ||
                      !strncmp(part,"MSAA NEEDS HD",13) || !strncmp(part,"QUIT THE GAME",13);
        label(top+48+20*i,part,2,15,55,highlight?0xfffebf13:0xffc7d8f6);
        line+=length;
        if(*line) line++;
    }
    if(columns.values && columns.values->hints){
        const char *hint=columns.values->hints[active->focus];
        if(hint)label(top+48+20*body_rows,hint,2,15,55,0xff8adfff);
    }
    for(int i=0;i<active->rows;i++)button(row_y+row_step*i,i);
    const char *footer=active->rows==1?"ENTER OR ESC   BACK":"ARROWS   MOVE     ENTER   SELECT     ESC   BACK";
    if(fc_pad_connected())footer=active->rows==1?"ENTER / A   OK      ESC / B   BACK":
        "ARROWS / D-PAD    ENTER / A   SELECT    ESC / B   BACK";
    label(bottom/2-17,footer,2,14,55,0xff75b9ff);
}
static void panel_capture(SDL_Renderer *r,const SDL_Rect *fit){
    char path[2048];
    snprintf(path,sizeof path,"%s/panel-%03d.bmp",captures,sequence++);
    SDL_Surface *frame=SDL_RenderReadPixels(r,fit);
    if(!frame)return;
    SDL_Surface *s=SDL_ConvertSurface(frame,SDL_PIXELFORMAT_ARGB8888);
    if(s){SDL_SaveBMP(s,path);SDL_DestroySurface(s);}
    SDL_DestroySurface(frame);
}
/* Never change the guest framebuffer. Dialogs and Pause draw the same
   controls above different pictures, each with a single veil. */
static int draw(SDL_Renderer *r,const SDL_Rect *fit,const SDL_FRect *shade,Uint32 tint){
    painted=0;
    if(!active || !r || fit->w<1 || fit->h<1)return 0;
    if(ui.renderer!=r){
        fc_panel_close();
        ui.renderer=r;
    }
    if(!ui.font)ui.font=letter_sheet(r);
    if(!ui.font)return 0;
    if(ui.art && (ui.fit.w!=fit->w || ui.fit.h!=fit->h)){
        SDL_DestroyTexture(ui.art);
        ui.art=NULL;
    }
    ui.fit=*fit;
    Uint8 red,green,blue,alpha;
    SDL_BlendMode blend;
    if(!SDL_GetRenderDrawBlendMode(r,&blend) || !SDL_GetRenderDrawColor(r,&red,&green,&blue,&alpha))return 0;
    ui.failed=!SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_BLEND) ||
              !SDL_SetRenderDrawColor(r,tint>>16,tint>>8,tint,tint>>24) ||
              !SDL_RenderFillRect(r,shade) ||
              !SDL_SetRenderDrawBlendMode(r,SDL_BLENDMODE_NONE);
    paint();
    SDL_SetRenderDrawBlendMode(r,blend);
    SDL_SetRenderDrawColor(r,red,green,blue,alpha);
    painted=!ui.failed;
    if(painted && capture_requested)panel_capture(r,fit);
    return painted;
}
void fc_panel_paint(SDL_Renderer *r,const SDL_Rect *fit,int extended_width){
    SDL_FRect shade;
    SDL_RectToFRect(fit,&shade);
    if(extended_width){shade.x=0;shade.w=extended_width;}
    draw(r,fit,&shade,FC_PANEL_SHADE);
}
/* Match the host's 640x480 panel placement, independently of the
   viewport occupied by the gameplay behind it. */
static SDL_Rect panel_rect(int w,int h){
    FcMenuView fit=fc_menu_view(w,h);
    return (SDL_Rect){fit.x,fit.y,fit.w,fit.h};
}
static int hit(float x,float y,SDL_Window *win,double *panel_x){
    if(!win) return -1;
    int w,h,pw,ph;
    SDL_GetWindowSize(win,&w,&h);
    SDL_Renderer *ren=SDL_GetRenderer(win);
    if(w<1 || h<1 || !ren || !SDL_GetCurrentRenderOutputSize(ren,&pw,&ph) || pw<2 || ph<2)return -1;
    SDL_Rect dst=panel_rect(pw,ph);
    double cx=fc_menu_cell(x,w,pw,dst.x,dst.w,PANEL_W)*0.5;
    double cy=fc_menu_cell(y,h,ph,dst.y,dst.h,PANEL_H)*0.5;
    if(panel_x)*panel_x=cx;
    int custom=columns.values && columns.values->page>=FC_SETTINGS_HOME;
    if(control_page || active==&pc_guide || custom){
        if(custom && columns.values->page==FC_SETTINGS_REPLAY &&
           replay_track_hit(columns.values->replay,cx,cy))return REVIEW_SEEK;
        for(int i=0;i<active->rows;i++){
            SDL_Rect b=control_page?control_box(control_page->page,i):
                       custom && columns.values->page==FC_SETTINGS_REPLAY?replay_box(active,columns.values->replay,i):
                       custom?settings_box(active,columns.values,i):pc_guide_box(i);
            if(!(active->inactive&(1u<<i)) && cx>=b.x && cx<b.x+b.w && cy>=b.y && cy<b.y+b.h)
                return i;
        }
        return -1;
    }
    if(cx<150 || cx>=490) return -1;
    for(int i=0;i<active->rows;i++)
        if(fabs(cy-row_y-row_step*i)<=button_radius && !(active->inactive&(1u<<i))) return i;
    return -1;
}
static int reverse_at(int row,double x){
    /* A click on a name or value always steps forward. Only the visible
       previous arrow and its padding step back. Pickers have no arrows. */
    if(columns.values && columns.values->page!=FC_SETTINGS_ROWS)return 0;
    if(setting_value(row))return fabs(2*x-columns.left)<24;
    if(control_page && control_page->page==FC_CONTROLS_STICKS && row<2)
        return fabs(x-control_box(control_page->page,row).x-23)<16;
    const char *label=active->labels[row];
    return label && label[0]=='<' && fabs(x-(320-5*((int)strlen(label)-1)))<16;
}
static int press_direction(int row,double x){
    if(columns.values && columns.values->page==FC_SETTINGS_AUDIO && row<3)return audio_button(x);
    if(columns.values && columns.values->page==FC_SETTINGS_REPLAY && setting_value(row))
        return replay_arrow(replay_box(active,columns.values->replay,row),x);
    return reverse_at(row,x)?-1:1;
}
static void move(int delta){
    if(control_page && control_page->page==FC_CONTROLS_REMAP){
        remap_direction(active,delta>0?SDL_SCANCODE_DOWN:SDL_SCANCODE_UP);
        painted=0;
        return;
    }
    int n=active->rows;
    for(int i=0;i<n;i++){
        active->focus=(active->focus+n+delta)%n;
        if(!(active->inactive&(1u<<active->focus))) break;
    }
    painted=0;
}

/* Original mode clears the primary on the way into Pause. Remember its
   last gameplay frame while the pixels are available to the observer.
   The HD renderer already retains its own display texture. */
static uint16_t software[480][640];
static int software_ready,software_adjusted;
/* Apply user brightness to the existing pause copy. The renderer can
   upload that copy directly, leaving the game and recording untouched. */
const uint8_t *fc_panel_software_picture(void){
    return software_ready && software_adjusted?(const uint8_t *)software:NULL;
}
static void copy_software(const uint8_t *px,int pitch){
    if(pitch==1280)memcpy(software,px,sizeof software);
    else for(int y=0;y<480;y++)memcpy(software[y],px+y*pitch,sizeof software[y]);
    int level=fc_brightness(fc_appearance());
    software_adjusted=level!=0;
    if(level){
        static int previous;
        static uint16_t table[65536];
        if(previous!=level){
            for(int i=0;i<65536;i++)table[i]=fc_midtone_565((uint16_t)i,level);
            previous=level;
        }
        for(int y=0;y<480;y++)for(int x=0;x<640;x++)
            software[y][x]=table[software[y][x]];
    }
}
void fc_panel_game_frame(const uint8_t *px,int w,int h,int pitch,int bpp){
    unsigned phase=MEM32(0x511fb8);
    if(phase==8)return;
    software_ready=phase==4 && px && w==640 && h==480 && bpp==16 && pitch>=1280;
    if(software_ready)copy_software(px,pitch);
}
/* While the viewer is paused, each step comes from raw history.
   The SDL texture owns the selected picture as soon as it is uploaded. */
SDL_Surface *fc_panel_classic_frame(const uint8_t *history){
    if(history)copy_software(history,sizeof software[0]);
    return SDL_CreateSurfaceFrom(640,480,SDL_PIXELFORMAT_RGB565,software,sizeof software[0]);
}
/* Keep the same picture while the dialog owns input, including submenus. */
static struct {
    SDL_Texture *scene;
    int w,h,inspecting,integer;
    SDL_FlipMode flip;
} backdrop;
void fc_panel_pause_end(void){
    software_ready=0;
    if(backdrop.scene)SDL_DestroyTexture(backdrop.scene);
    memset(&backdrop,0,sizeof backdrop);
}
int fc_panel_pause_image(SDL_Surface *frame,int hd){
    SDL_Window *win=fc_game_window();
    SDL_Renderer *ren=win?SDL_GetRenderer(win):NULL;
    if(!ren || !frame || backdrop.inspecting)return 0;
    SDL_Texture *texture=SDL_CreateTextureFromSurface(ren,frame);
    if(!texture)return 0;
    int integer=0;
    SDL_ScaleMode scale=SDL_SCALEMODE_LINEAR;
    if(!hd){
        const char *filter=hle_screen_settings(NULL,NULL);
        integer=!strcmp(filter,"integer");
        if(integer || !strcmp(filter,"nearest"))scale=SDL_SCALEMODE_NEAREST;
    }
    if(!SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_NONE) ||
       !SDL_SetTextureScaleMode(texture,scale)){
        SDL_DestroyTexture(texture);
        return 0;
    }
    if(backdrop.scene)SDL_DestroyTexture(backdrop.scene);
    backdrop.scene=texture;
    backdrop.flip=hd?SDL_FLIP_VERTICAL:SDL_FLIP_NONE;
    backdrop.integer=integer;
    backdrop.w=frame->w;backdrop.h=frame->h;
    return 1;
}
void fc_panel_pause_begin(void){
    SDL_Surface *frame=fc_scene_pause_frame();
    int hd=frame!=NULL;
    if(!frame && software_ready && !fc_scene_active()){
        frame=fc_panel_classic_frame(NULL);
        if(frame)fprintf(stderr,"pause backdrop software 640x480\n");
    }
    if(!frame)return;
    fc_panel_pause_image(frame,hd);
    SDL_DestroySurface(frame);
}
static int draw_pause(SDL_Window *win){
    if(!backdrop.scene)return 0;
    SDL_Renderer *ren=SDL_GetRenderer(win);
    int w,h;
    if(!ren || !SDL_GetCurrentRenderOutputSize(ren,&w,&h) || w<2 || h<2)return 0;
    int dw=SDL_min(w,(int)((int64_t)h*backdrop.w/backdrop.h));
    int dh=SDL_min(h,(int)((int64_t)w*backdrop.h/backdrop.w));
    if(backdrop.integer){
        FcDisplayPixels fit=fc_classic_fit(w,h,1);
        dw=fit.w;dh=fit.h;
    }
    SDL_FRect scene={(w-dw)/2,(h-dh)/2,dw,dh};
    SDL_Rect bounds=panel_rect(w,h);
    Uint8 r,g,b,a;
    SDL_GetRenderDrawColor(ren,&r,&g,&b,&a);
    SDL_SetRenderDrawColor(ren,0,0,0,255);
    int ok=SDL_RenderClear(ren) &&
           SDL_RenderTextureRotated(ren,backdrop.scene,NULL,&scene,0,NULL,backdrop.flip);
    /* A single black veil keeps the brightness consistent. SDL's
       software renderer can apply color modulation twice when scaling. */
    if(ok && !backdrop.inspecting)ok=draw(ren,&bounds,&scene,0x73000000u);
    SDL_SetRenderDrawColor(ren,r,g,b,a);
    if(ok)SDL_RenderPresent(ren);
    else if(!backdrop.inspecting){painted=0;fc_panel_pause_end();}
    return ok;
}
/* The replay owns the simulation clock. Reuse its last presented image,
   including the HD vertical flip, without pumping guest messages or drawing
   a second game frame. The ordinary panel pad gate waits for neutral. */
int fc_panel_inspect_frame(int (*abort_check)(void *),Uint64 until){
    SDL_Window *win=fc_game_window();
    if(!win || !backdrop.scene || backdrop.inspecting || active || hle_screen_overlay_hook)return -1;
    if(fc_window_close_requested())return 0;
    backdrop.inspecting=1;
    int cursor=SDL_CursorVisible(),redraw=1,result=0;
    SDL_HideCursor();
    for(;;){
        if(abort_check && abort_check(NULL)<0)break;
        if(redraw && !(SDL_GetWindowFlags(win)&SDL_WINDOW_MINIMIZED)){
            if(!draw_pause(win)){result=-1;break;}
            redraw=0;
        }
        fc_pad_pump(FC_PAD_PANEL);
        SDL_Event e;
        Uint64 now=SDL_GetTicks();
        int wait=until?(now>=until?0:(int)SDL_min(until-now,12)):12;
        if(!panel_wait_ms(&e,wait)){
            if(until && SDL_GetTicks()>=until){result=FC_INSPECT_NEXT;break;}
            continue;
        }
        if(e.type==SDL_EVENT_QUIT || e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED){
            hle_post_message(hle_first_hwnd(),0x10,0,0);
            break;
        }
        if(e.type==SDL_EVENT_WINDOW_RESIZED || e.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
           e.type==SDL_EVENT_WINDOW_EXPOSED || e.type==SDL_EVENT_WINDOW_RESTORED)redraw=1;
        if(e.type==SDL_EVENT_MOUSE_BUTTON_DOWN)break;
        if(e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN && fc_pad_enabled() &&
           e.gbutton.button==SDL_GAMEPAD_BUTTON_START)break;
        if(e.type!=SDL_EVENT_KEY_DOWN || e.key.repeat || (e.key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT)))continue;
        SDL_Scancode key=e.key.scancode;
        if(key==SDL_SCANCODE_RIGHT){result=FC_INSPECT_STEP;break;}
        if(key==SDL_SCANCODE_LEFT){
            result=(e.key.mod&SDL_KMOD_SHIFT)?FC_INSPECT_PREVIOUS:FC_INSPECT_REWIND;
            break;
        }
        if(key==SDL_SCANCODE_N){result=FC_INSPECT_NOTE;break;}
        if(key==SDL_SCANCODE_F8){result=FC_INSPECT_MARK;break;}
        if(key==SDL_SCANCODE_ESCAPE || key==SDL_SCANCODE_RETURN ||
           key==SDL_SCANCODE_KP_ENTER || key==SDL_SCANCODE_SPACE)break;
    }
    if(result!=FC_INSPECT_NEXT){
        fc_pad_pump(FC_PAD_OFF);
        if(cursor)SDL_ShowCursor();else SDL_HideCursor();
    }
    backdrop.inspecting=0;
    if(result>=0 && result!=FC_INSPECT_NEXT)
        fprintf(stderr,"replay inspect frame=%dx%d step=%d\n",backdrop.w,backdrop.h,result);
    return result;
}
/* SDL supplies composed characters separately from navigation keys. Keep a
   private draft and use the same alphabet as the bookmark stored on disk. */
typedef struct {
    char text[FC_REPLAY_NOTE_MAX+1],body[48];
    fc_replay_view view;
    int length,caret,limit;
} note_editor;
static void note_update(note_editor *note,fc_panel *p,const char *warning){
    snprintf(note->body,sizeof note->body,"TYPE ON THE KEYBOARD    %d / %d",note->length,note->limit);
    note->view=(fc_replay_view){.screen=FC_EDIT_NOTE,
        .moment={.note=note->text,.warning=warning,.caret=note->caret}};
    int blank=!note->text[strspn(note->text," ")];
    if(blank)p->focus=1;
    p->inactive=blank;
    painted=0;
}
static int note_event(note_editor *note,fc_panel *p,const SDL_Event *e){
    const char *warning=NULL;
    int before=note->length;
    char *text=note->text;
    if(e->type==SDL_EVENT_TEXT_INPUT){
        for(const unsigned char *s=(const unsigned char *)e->text.text;*s;s++){
            int c=*s;
            if(c>='a' && c<='z')c+='A'-'a';
            if(!fc_replay_note_char(c)){
                warning="UNSUPPORTED CHARACTER SKIPPED.";
                continue;
            }
            if(note->length==note->limit){
                warning="NOTE FULL. ERASE A CHARACTER TO ADD MORE.";
                break;
            }
            memmove(text+note->caret+1,text+note->caret,note->length-note->caret+1);
            text[note->caret++]=(char)c;
            note->length++;
        }
    }else if(e->type==SDL_EVENT_KEY_DOWN){
        switch(e->key.scancode){
        case SDL_SCANCODE_SPACE:return 1; /* text input, never a button press */
        case SDL_SCANCODE_LEFT:if(note->caret)note->caret--;break;
        case SDL_SCANCODE_RIGHT:if(note->caret<note->length)note->caret++;break;
        case SDL_SCANCODE_HOME:note->caret=0;break;
        case SDL_SCANCODE_END:note->caret=note->length;break;
        case SDL_SCANCODE_BACKSPACE:
            if(!note->caret)return 1;
            note->caret--;
            /* fall through */
        case SDL_SCANCODE_DELETE:
            if(note->caret<note->length){
                memmove(text+note->caret,text+note->caret+1,note->length-note->caret);
                note->length--;
            }
            break;
        default:return 0;
        }
    }else return 0;
    /* Editing takes focus back from a hovered Cancel. Leave an explicit
       choice intact on caret movement or a rejected character. */
    if(note->length!=before)p->focus=0;
    note_update(note,p,warning);
    return 1;
}
static int show(fc_panel *p,int (*refresh)(void *),void *context,
                const fc_control_view *view,fc_pad_capture *capture,const fc_panel_values *values,
                note_editor *note){
    /* A nested panel may already have posted WM_CLOSE. Unwind to the
       guest message pump instead of opening the parent panel again. */
    if(fc_window_close_requested())return FC_BACK;
    int guide=p==&pc_guide;
    fc_audio_view *audio=values && values->page==FC_SETTINGS_AUDIO?values->audio:NULL;
    const fc_replay_view *replay=values && values->page==FC_SETTINGS_REPLAY?values->replay:NULL;
    fc_replay_track *track=replay && replay->screen==FC_REVIEW?replay->moment.track:NULL;
    int testing=view && view->page==FC_CONTROLS_TEST;
    int remap=view && view->page==FC_CONTROLS_REMAP;
    SDL_JoystickID tester=testing?view->info->instance:FC_PAD_AUTO;
    int start_held=testing && view->info->start_held;
    fc_pad_mode mode=testing && view->follow_auto?FC_PAD_TEST:
                     testing || capture?FC_PAD_OFF:FC_PAD_PANEL;
    if(remap && !view->listening)mode=FC_PAD_REMAP;
    SDL_Window *win=fc_game_window();
    if(!win || active || backdrop.inspecting || p->rows<1 || p->rows>FC_MAX_ROWS) return FC_BACK;
    int answer=FC_BACK,pressed=-1,pressed_direction=0,seen=0,back_pressed=0;
    body_rows=1;
    for(const char *s=p->body;*s;s++) if(*s=='\n') body_rows++;
    int extra=20*(body_rows-1+(values && values->hints));
    /* Fit longer settings pages by tightening button padding. Keep the
       font, pointer targets and keyboard order aligned at every scale. */
    row_step=values?SDL_min(32,(460-94-extra)/p->rows):32;
    if(!view && (!values || values->page<FC_SETTINGS_HOME) &&
       (row_step<23 || 94+row_step*p->rows+extra>460))return FC_BACK;
    button_radius=SDL_min(12,(row_step-3)/2);
    top=240-(94+row_step*p->rows+extra)/2;
    row_y=top+78+extra;
    /* The panel consumes SDL_EVENT_KEY_UP events, including the release of the
       key that opened Pause. Clear the host device state on the change of
       focus or the guest keeps seeing held controls after Resume. */
    for(unsigned key=1;key<256;key++) {
        if(hle_input_vk(key)&0x80) hle_input_key_state(key,0);
    }
    active=p;
    columns=setting_layout(p,values);
    control_page=view;
    painted=0;
    if(p->inactive&(1u<<p->focus)) move(1);
    int old=SDL_CursorVisible();
    SDL_ShowCursor();
    fprintf(stderr,"panel open %s focus=%d\n",p->title,p->focus);
    Uint32 refreshed=SDL_GetTicks();
    int connected=fc_pad_connected();
    for(;;){
        if(refresh && (Uint32)SDL_GetTicks()-refreshed>=50){
            refreshed=SDL_GetTicks();
            int state=refresh(context);
            if(state<0)break;
            if(testing && tester!=view->info->instance){
                tester=view->info->instance;
                start_held=view->info->start_held;
            }
            if(state)painted=0;
        }
        if(!painted || !seen){
            if(guide && p->focus<PC_TOPICS){
                if(!seen || pc_topic!=p->focus)
                    fprintf(stderr,"guide topic=%d %s\n",p->focus,p->labels[p->focus]);
                pc_topic=p->focus;
            }
            capture_requested=scripted && captures && !note;
            if(!draw_pause(win))hle_screen_present();
            capture_requested=0;
            if(!painted) { fprintf(stderr,"panel unavailable\n"); break; }
            seen=1;
        }
        fc_pad_pump(mode);
        if(!view){
            int present=fc_pad_connected();
            if(present!=connected){connected=present;painted=0;}
            if(!present)panel_pad_hints=0;
        }
        if(drive_panel && !drive_panel()) break;
        SDL_Event e;
        if(!panel_wait(&e))continue;
        panel_hint_change(&e);
        if(e.type==SDL_EVENT_QUIT || e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED){
            hle_post_message(hle_first_hwnd(),0x10,0,0);
            break;
        }
        if(note && note_event(note,p,&e))continue;
        if(capture){
            int control=fc_pad_capture_event(capture,&e);
            if(control==FC_PAD_CANCEL){
                /* Start cancels deliberately. Focus and device loss also
                   end capture, without selecting anything. */
                back_pressed=e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN;
                break;
            }
            if(control>=0){answer=FC_BUTTON+control;break;}
        }
        /* A quick Start tap can fall entirely between meter refreshes.
         * Ignore presses from other controllers and a held entry key. */
        if(tester!=FC_PAD_AUTO && (e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type==SDL_EVENT_GAMEPAD_BUTTON_UP) &&
           e.gbutton.which==tester && e.gbutton.button==SDL_GAMEPAD_BUTTON_START){
            if(e.type==SDL_EVENT_GAMEPAD_BUTTON_UP)start_held=0;
            else if(!start_held){back_pressed=1;break;}
        }
        if(fc_is_window_event(e.type)){
            if(e.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || e.type==SDL_EVENT_WINDOW_RESIZED ||
               e.type==SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED){
                if(values && values->resized)values->resized(context);
                painted=0;
            }
            if(e.type==SDL_EVENT_WINDOW_EXPOSED || e.type==SDL_EVENT_WINDOW_RESTORED)painted=0;
            if(e.type==SDL_EVENT_WINDOW_FOCUS_LOST){
                pressed=-1;
                if(audio){audio->dragging=-1;painted=0;}
                if(track)replay_preview(track,-1,0);
            }
        }else if(e.type==SDL_EVENT_MOUSE_WHEEL){
            if(!e.wheel.integer_y)continue;
            if(track){pressed=-1;replay_preview(track,-1,0);}
            int direction=e.wheel.integer_y>0?-1:1;
            move(e.wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-direction:direction);
        }else if(e.type==SDL_EVENT_MOUSE_MOTION){
            double x;
            int i=hit(e.motion.x,e.motion.y,win,&x);
            if(track){
                replay_preview(track,i==REVIEW_SEEK?replay_position(x):-1,0);
                if(i==REVIEW_SEEK || pressed==REVIEW_SEEK)continue;
            }
            if(audio && audio->dragging>=0){
                if(i==pressed){
                    int level=audio_position(x);
                    if(level!=audio->position){audio->position=level;painted=0;}
                }
                continue;
            }
            if(i>=0 && i!=p->focus){p->focus=i;painted=0;}
        }else if(e.type==SDL_EVENT_MOUSE_BUTTON_DOWN){
            if(e.button.button==SDL_BUTTON_RIGHT){
                if(track && (track->keyboard || pressed==REVIEW_SEEK)){
                    pressed=-1;replay_preview(track,-1,0);continue;
                }
                back_pressed=1;break;
            }
            if(e.button.button==SDL_BUTTON_LEFT) {
                double x;
                pressed=hit(e.button.x,e.button.y,win,&x);
                if(track){
                    replay_preview(track,pressed==REVIEW_SEEK?replay_position(x):-1,0);
                    if(pressed==REVIEW_SEEK)continue;
                }
                if(pressed>=0){
                    p->focus=pressed;
                    pressed_direction=press_direction(pressed,x);
                    painted=0;
                }
                if(audio && pressed>=0 && pressed<3){
                    if(x>=AUDIO_START-4 && x<=AUDIO_END+4){
                        audio->dragging=pressed;
                        audio->position=audio_position(x);
                    }else if(!pressed_direction)pressed=-1;
                }
            }
        }else if(e.type==SDL_EVENT_MOUSE_BUTTON_UP && e.button.button==SDL_BUTTON_LEFT){
            double x;
            if(track && pressed==REVIEW_SEEK){
                if(hit(e.button.x,e.button.y,win,&x)==REVIEW_SEEK){
                    track->position=replay_position(x);
                    answer=REVIEW_SEEK;
                    break;
                }
                pressed=-1;replay_preview(track,-1,0);continue;
            }
            if(pressed>=0 && pressed==hit(e.button.x,e.button.y,win,&x)){
                /* The topic already follows focus. Only Back dismisses it. */
                if(guide && pressed!=PC_TOPICS){fc_panel_click();pressed=-1;continue;}
                /* Never reverse an adjustment when a pointer drifts off
                   the pressed button. A drag belongs to the whole track. */
                if(audio && audio->dragging>=0)audio->position=audio_position(x);
                else if(press_direction(pressed,x)!=pressed_direction){pressed=-1;continue;}
                p->focus=pressed;
                answer=pressed+(pressed_direction<0?FC_REVERSE:
                    replay && setting_value(pressed) && pressed_direction>0?2*FC_REVERSE:0);
                break;
            }
            if(audio){audio->dragging=-1;painted=0;}
            pressed=-1;
        }else if(e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat){
            SDL_Scancode key=e.key.scancode;
            if(panel_alt_shortcut(&e.key))continue;
            if(track){
                if(key==SDL_SCANCODE_LSHIFT || key==SDL_SCANCODE_RSHIFT)continue;
                int choosing=track->keyboard || pressed==REVIEW_SEEK;
                pressed=-1;
                if(key==SDL_SCANCODE_HOME || key==SDL_SCANCODE_END ||
                   ((key==SDL_SCANCODE_LEFT || key==SDL_SCANCODE_RIGHT) &&
                    (track->keyboard || p->focus==REVIEW_RESUME))){
                    int pos=track->keyboard?track->position:replay->moment.progress;
                    int step=e.key.mod&SDL_KMOD_SHIFT?1:50;
                    pos=key==SDL_SCANCODE_HOME?0:key==SDL_SCANCODE_END?TRACK_WIDTH:
                        pos+(key==SDL_SCANCODE_LEFT?-step:step);
                    p->focus=REVIEW_RESUME;
                    replay_preview(track,SDL_clamp(pos,0,TRACK_WIDTH),1);
                    continue;
                }
                if(track->keyboard && (key==SDL_SCANCODE_RETURN || key==SDL_SCANCODE_KP_ENTER ||
                                       key==SDL_SCANCODE_SPACE)){answer=REVIEW_SEEK;break;}
                replay_preview(track,-1,0);
                if(choosing && key==SDL_SCANCODE_ESCAPE)continue;
            }
            if(audio && audio->dragging>=0){
                pressed=-1;
                audio->dragging=-1;
                painted=0;
            }
            if(key==SDL_SCANCODE_ESCAPE){back_pressed=1;break;}
            if(guide){
                if(key==SDL_SCANCODE_LEFT){move(-1);continue;}
                if(key==SDL_SCANCODE_RIGHT){move(1);continue;}
                if(p->focus!=PC_TOPICS && (key==SDL_SCANCODE_RETURN ||
                   key==SDL_SCANCODE_KP_ENTER || key==SDL_SCANCODE_SPACE)){
                    fc_panel_click();
                    move(1);
                    continue;
                }
            }
            if(testing)continue;
            if(remap){
                if(key==SDL_SCANCODE_DELETE || key==SDL_SCANCODE_BACKSPACE){
                    int item=p->focus<FC_REMAP_BACK?p->focus+FC_UNMAP:p->focus;
                    if(item!=FC_REMAP_BACK && !(p->inactive&(1u<<item))){answer=item;break;}
                    continue;
                }
                if(remap_direction(p,key)){painted=0;continue;}
            }
            if(view && control_direction(view->page,&p->focus,key)){
                painted=0;
                continue;
            }
            if(values && (key==SDL_SCANCODE_LEFT || key==SDL_SCANCODE_RIGHT)){
                int right=key==SDL_SCANCODE_RIGHT;
                if(replay && replay_across(p,replay,right)){painted=0;continue;}
                if(values->page==FC_SETTINGS_DISPLAY){
                    display_across(p,values->display,right);
                    painted=0;
                    continue;
                }
                if(values->page==FC_SETTINGS_PICKER){move(right?1:-1);continue;}
                if(values->page==FC_SETTINGS_HOME && p->focus!=3){
                    if(p->focus>=p->rows-2){
                        p->focus=p->rows-2+right;
                        painted=0;
                    }
                    continue;
                }
            }
            if(capture && (key==SDL_SCANCODE_LEFT || key==SDL_SCANCODE_RIGHT))continue;
            if(key==SDL_SCANCODE_DOWN) move(1);
            if(key==SDL_SCANCODE_TAB) move(e.key.mod&SDL_KMOD_SHIFT?-1:1);
            if(key==SDL_SCANCODE_UP) move(-1);
            if(key==SDL_SCANCODE_LEFT || key==SDL_SCANCODE_RIGHT ||
               key==SDL_SCANCODE_RETURN || key==SDL_SCANCODE_KP_ENTER || key==SDL_SCANCODE_SPACE){
                if(p->inactive&(1u<<p->focus))continue;
                answer=p->focus+(key==SDL_SCANCODE_LEFT?FC_REVERSE:key==SDL_SCANCODE_RIGHT?2*FC_REVERSE:0);
                break;
            }
        }
    }
    /* A sideways press on an ordinary button has no action here.
       The page owners handle their own additional arrow shortcuts. */
    if(back_pressed || (answer>=0 && (answer<FC_REVERSE || answer>=FC_BUTTON ||
       setting_value(answer%FC_REVERSE) || (view && view->page==FC_CONTROLS_STICKS))))
        fc_panel_click();
    fc_pad_pump(FC_PAD_OFF);
    active=NULL;
    columns=(setting_columns){0};
    control_page=NULL;
    if(old)SDL_ShowCursor();else SDL_HideCursor();
    fprintf(stderr,"panel close %s action=%d\n",p->title,answer);
    return answer;
}
int fc_panel_show(fc_panel *p){
    return show(p,NULL,NULL,NULL,NULL,NULL,NULL);
}
int fc_panel_note(char *text,size_t capacity,int (*abort_check)(void *)){
    if(!text || !capacity)return 0;
    text[0]=0;
    if(capacity<2 || active || backdrop.inspecting || fc_window_close_requested())return 0;
    note_editor note={.limit=(int)SDL_min(capacity-1,(size_t)FC_REPLAY_NOTE_MAX)};
    fc_panel panel={"BOOKMARK NOTE",note.body,2,0,{"SAVE NOTE","CANCEL"},0};
    note_update(&note,&panel,NULL);
    SDL_Window *win=fc_game_window();
    if(!win)return 0;
    bool typing=SDL_TextInputActive(win);
    if(!typing && !SDL_StartTextInput(win))return 0;
    fc_panel_values values={.page=FC_SETTINGS_REPLAY,.replay=&note.view};
    int result=show(&panel,abort_check,NULL,NULL,NULL,&values,&note);
    if(!typing)SDL_StopTextInput(win);
    if(result!=0 || panel.inactive || fc_window_close_requested() ||
       (abort_check && abort_check(NULL)<0))return 0;
    memcpy(text,note.text,note.length+1);
    return 1;
}
int fc_panel_settings(fc_panel *p,const fc_panel_values *values,int (*refresh)(void *),void *context){
    return show(p,refresh,context,NULL,NULL,values,NULL);
}
int fc_panel_bind_input(fc_panel *p,const fc_control_view *view,SDL_JoystickID device){
    fc_pad_capture capture;
    fc_pad_pump(FC_PAD_OFF);
    if(!fc_pad_capture_begin(&capture,device))return FC_BACK;
    return show(p,NULL,NULL,view,&capture,NULL,NULL);
}
int fc_panel_controls(fc_panel *p,const fc_control_view *view,
                      int (*refresh)(void *),void *context){
    if(!view)return FC_BACK;
    if(view->page==FC_CONTROLS_TEST){
        if(!view->info)return FC_BACK;
        fc_pad_pump(FC_PAD_OFF);
    }
    return show(p,refresh,context,view,NULL,NULL,NULL);
}

/* A compact status ribbon for fitted tactical and results screens.
   Same pixels for SDL software and GL. The owner chooses orientation. */
static SDL_Surface *ribbon(const char *text,int scale,int flip,int selected){
    int len=(int)strlen(text);
    if(!len || len>55 || scale<1 || scale>8)return NULL;
    int w=(len*6+5)*scale,h=13*scale;
    SDL_Surface *s=SDL_CreateSurface(w,h,SDL_PIXELFORMAT_RGBA32);
    if(!s)return NULL;
    uint32_t fill=selected?SDL_MapSurfaceRGB(s,41,24,0):SDL_MapSurfaceRGB(s,3,14,35);
    uint32_t ink=selected?SDL_MapSurfaceRGB(s,255,239,184):SDL_MapSurfaceRGB(s,189,226,255);
    uint32_t line=selected?SDL_MapSurfaceRGB(s,254,191,19):SDL_MapSurfaceRGB(s,29,116,218);
    SDL_FillSurfaceRect(s,NULL,fill);
    SDL_Rect edge={0,0,w,scale};
    SDL_FillSurfaceRect(s,&edge,line);
    edge.y=h-scale;SDL_FillSurfaceRect(s,&edge,line);
    for(int i=0;i<len;i++){
        const char *g=strchr(alphabet,toupper((unsigned char)text[i]));
        if(!g)continue;
        for(int r=0;r<7;r++)for(int x=0;x<5;x++)
            if(glyphs[g-alphabet][r] & (16>>x)){
                SDL_Rect box={(3+i*6+x)*scale,(3+(flip?6-r:r))*scale,scale,scale};
                SDL_FillSurfaceRect(s,&box,ink);
            }
    }
    return s;
}
SDL_Surface *fc_ribbon(const char *text,int scale,int flip){
    return ribbon(text,scale,flip,0);
}

/* Redraw a retained HD submission only when a setting changes. Cache the
   previous pair so alternating at 4K doesn't repeatedly read back the GPU. */
/* The visible order also drives mouse targets and pad navigation. */
enum { PRESET,SHADOWS,FILTER,MSAA, GLOWS,LIGHTS,ZOOM,HIDE,UNDO,
       UNITS,WALLS,FIRE, TEXTURE_LABEL,MODE,SWAP,KEEP, TOOLS };
static const enum fc_look_action compare_action[TOOLS]={
    [PRESET]=FC_EDIT_PRESET,[SHADOWS]=FC_EDIT_SHADOWS,[FILTER]=FC_EDIT_FILTER,
    [MSAA]=FC_EDIT_MSAA,[GLOWS]=FC_EDIT_GLOWS,[LIGHTS]=FC_EDIT_LIGHTS,
    [UNITS]=FC_EDIT_ACTORS,[WALLS]=FC_EDIT_BARRIERS,[FIRE]=FC_EDIT_FIRE,
    [MODE]=FC_EDIT_UPSCALING
};
typedef struct {
    SDL_Texture *image;
    int look,mode,w,h,unavailable;
    enum fc_texture_status coverage;
} comparison;
static int matches(const comparison *view,int look,int mode){
    return view->image && view->look==look && view->mode==mode;
}
static int compare_image(SDL_Renderer *ren,comparison views[2],int look,int mode){
    if(matches(views,look,mode))return 1;
    comparison tmp=views[0];views[0]=views[1];views[1]=tmp;
    if(matches(views,look,mode))return 1;
    SDL_DestroyTexture(views[0].image);
    views[0]=(comparison){.look=look,.mode=mode};
    SDL_Surface *bmp=fc_scene_texture_preview(look,mode,&views[0].unavailable,&views[0].coverage);
    if(!bmp)return 0;
    views[0].w=bmp->w;views[0].h=bmp->h;
    SDL_Texture *image=views[0].image=SDL_CreateTextureFromSurface(ren,bmp);
    SDL_DestroySurface(bmp);
    if(!image)return 0;
    SDL_SetTextureBlendMode(image,SDL_BLENDMODE_NONE);
    return 1;
}
const char *fc_panel_texture_name(int mode){
    switch(mode){
    case FC_TEXTURE_DIRECT:return "PC 16-BIT";
    case FC_TEXTURE_2X:return "2X";
    case FC_TEXTURE_4X:return "4X";
    case FC_TEXTURE_4X_SHARP:return "4X SHARPENED";
    default:return "OFF";
    }
}
/* A pad changes the highlighted control with left/right. Keyboard
   labels start with the actual shortcut, including the word SPACE. */
static const char *shortcut_label(const char *text,int pad){
    const char *space=pad?strchr(text,' '):NULL;
    return space?space+1:text;
}
static int draw_compare_label(SDL_Renderer *ren,const char *text,int selected,
                              int warn,SDL_Rect dst){
    SDL_Surface *s=ribbon(text,4,0,selected);
    if(!s)return 0;
    SDL_Texture *t=SDL_CreateTextureFromSurface(ren,s);
    SDL_DestroySurface(s);
    if(!t)return 0;
    SDL_SetTextureScaleMode(t,SDL_SCALEMODE_LINEAR);
    if(warn)SDL_SetTextureColorMod(t,255,177,76);
    SDL_FRect box;
    SDL_RectToFRect(&dst,&box);
    int ok=SDL_RenderTexture(ren,t,NULL,&box);
    SDL_DestroyTexture(t);
    return ok;
}
static int compare_tools(SDL_Renderer *ren,SDL_Rect area,SDL_Rect boxes[TOOLS],
                         const comparison *view,int focus,int zoom,int alternate){
    int look=view->look,pad=panel_pad_hints && fc_pad_connected();
    char preset[16],swap[16];
    snprintf(preset,sizeof preset,"TAB %s",fc_look_preset(look,view->mode));
    snprintf(swap,sizeof swap,"%sTO %s",pad?"":"V ",
             !alternate?"ORIGINAL":alternate==FC_TEXTURE_4X_SHARP?"4X SHARP":fc_panel_texture_name(alternate));
    const char *names[TOOLS]={
        [PRESET]=preset,
        [SHADOWS]=look&FC_LOOK_SHADOW?"S SHADOWS SURFACE":"S SHADOWS CLASSIC",
        [FILTER]=look&FC_LOOK_SMOOTH?"T FILTER SOFT":"T FILTER ORIGINAL",
        [MSAA]=view->unavailable&FC_LOOK_AA?"M MSAA N/A":look&FC_LOOK_AA?"M MSAA 4X":"M MSAA OFF",
        [GLOWS]=view->unavailable&FC_LOOK_GLOW?"G GLOWS N/A":look&FC_LOOK_GLOW?"G GLOWS ON":"G GLOWS OFF",
        [LIGHTS]=view->unavailable&FC_LOOK_DYNAMIC?"L LIGHTS N/A":look&FC_LOOK_DYNAMIC?"L LIGHTS ON":"L LIGHTS OFF",
        [ZOOM]=zoom?"Z ZOOM 3X":"Z ZOOM 1X",[HIDE]="SPACE HIDE",[UNDO]="R UNDO EDITS",
        [UNITS]=view->unavailable&FC_LOOK_ACTORS?"U UNIT LIGHT N/A":
                look&FC_LOOK_ACTORS?"U UNIT LIGHT ON":"U UNIT LIGHT OFF",
        [WALLS]=!fc_light_receivers(look)?"B NEEDS LIGHTS":view->unavailable&FC_LOOK_BARRIERS?
                "B WALL BLOCK N/A":look&FC_LOOK_BARRIERS?"B WALL BLOCK ON":"B WALL BLOCK OFF",
        [FIRE]=view->unavailable&FC_LOOK_FIRE?"F SOFT FIRE N/A":
               look&FC_LOOK_FIRE?"F SOFT FIRE ON":"F SOFT FIRE OFF",
        [TEXTURE_LABEL]=view->coverage==FC_TEXTURE_UNAVAILABLE?"NO MATCH HERE":
                        view->coverage==FC_TEXTURE_PARTIAL?"PARTIAL HERE":pad?"UPSCALING":"X UPSCALING",
        [MODE]=fc_panel_texture_name(view->mode),[SWAP]=swap,[KEEP]=pad?"A/B SAVE":"ENTER/ESC SAVE"
    };
    for(int i=PRESET;i<=FIRE;i++)names[i]=shortcut_label(names[i],pad);
    int cell=SDL_min(area.w/4,area.h*28/100);
    int h=cell*13/89,gap=SDL_max(1,h/10);
    if(h<=2*gap)return 0;
    for(int i=0;i<TOOLS;i++){
        /* Keep the texture list under its label. Each row has stable
           targets across both short and long state names. */
        int row=i<GLOWS?0:i<UNITS?1:i<TEXTURE_LABEL?2:3;
        static const int first[]={PRESET,GLOWS,UNITS,TEXTURE_LABEL,TOOLS};
        int col=i-first[row],columns=first[row+1]-first[row];
        int cells=row==1?12:row==3?14:17;
        int selected=i==focus,len=(int)strlen(names[i]);
        if(len>cells)return 0;
        char text[18]="                 ";
        text[cells]=0;
        memcpy(text+(cells-len)/2,names[i],len);
        if(i==MODE)text[cells-1]='>';
        else if(selected && len<=cells-2){text[0]='<';text[cells-1]='>';}
        int x=area.x+area.w/2-2*cell+col*4*cell/columns+gap;
        int y=area.y+area.h/40+row*(h+gap)+(row==3?gap:0);
        boxes[i]=(SDL_Rect){x,y,4*cell/columns-gap*2,h};
        int warn=(i==TEXTURE_LABEL && view->coverage) || (i==WALLS && !fc_light_receivers(look));
        if(!draw_compare_label(ren,text,selected,warn,boxes[i]))return 0;
    }
    return 1;
}
/* The picker stays in the scene. The four choices use the same columns
 * as the ribbon above them and never trigger a new preview on hover. */
static int compare_choices(SDL_Renderer *ren,const SDL_Rect boxes[TOOLS],
                           SDL_Rect choices[FC_TEXTURE_CHOICES],int selected,int focus){
    _Static_assert(FC_TEXTURE_CHOICES==4,"one additional four-button row");
    for(int i=0;i<FC_TEXTURE_CHOICES;i++){
        choices[i]=boxes[TEXTURE_LABEL+i];
        choices[i].y+=choices[i].h+SDL_max(1,choices[i].h/10);
        char text[15]="              ";
        const char *name=fc_panel_texture_name(fc_texture_choices[i]);
        size_t len=strlen(name);
        if(len>12)return 0;
        memcpy(text+(14-len)/2,name,len);
        if(fc_texture_choices[i]==selected)text[0]='>';
        if(!draw_compare_label(ren,text,i==focus,0,choices[i]))return 0;
    }
    return 1;
}
static int compare_hit(SDL_Window *win,const SDL_Rect *boxes,int n,float x,float y,int rw,int rh){
    int lw,lh;
    SDL_GetWindowSize(win,&lw,&lh);
    if(lw<=0 || lh<=0)return -1;
    SDL_Point p={(int)(x*rw/lw),(int)(y*rh/lh)};
    for(int i=0;i<n;i++)if(SDL_PointInRect(&p,boxes+i))return i;
    return -1;
}
int fc_panel_compare(int *appearance,int *texture){
    SDL_Window *win=fc_game_window();
    SDL_Renderer *ren=win?SDL_GetRenderer(win):NULL;
    if(active || backdrop.inspecting || !ren)return -1;
    /* Every ordinary exit keeps the displayed result. Undo returns to the
       initial settings for comparison without leaving the screen. */
    comparison views[2]={0};
    int look=*appearance,mode=*texture,trial=mode?mode:FC_TEXTURE_4X;
    int changed=1,hidden=0,zoom=0,cursor=0,result=0,pad=fc_pad_connected();
    int picker=-1;
    SDL_Rect boxes[TOOLS]={0},choices[FC_TEXTURE_CHOICES]={0};
    int old=SDL_CursorVisible(),rw=0,rh=0;
    Uint8 red,green,blue,alpha;
    SDL_GetRenderDrawColor(ren,&red,&green,&blue,&alpha);
    for(;;){
        int alternate=mode?FC_TEXTURE_ORIGINAL:trial;
        if(changed){
            if(hidden)SDL_HideCursor();else SDL_ShowCursor();
            if(!SDL_GetCurrentRenderOutputSize(ren,&rw,&rh) || rw<=0 || rh<=0 ||
               !compare_image(ren,views,look,mode)){result=-1;break;}
            int w=views[0].w,h=views[0].h;
            int ww=SDL_min(rw,(int)((int64_t)rh*w/h)),hh=SDL_min(rh,(int)((int64_t)rw*h/w));
            SDL_Rect dst={(rw-ww)/2,(rh-hh)/2,ww,hh};
            SDL_FRect crop={w/3,h/3,w/3,h/3},box;
            SDL_RectToFRect(&dst,&box);
            SDL_SetTextureScaleMode(views[0].image,zoom?SDL_SCALEMODE_NEAREST:SDL_SCALEMODE_LINEAR);
            SDL_SetRenderDrawColor(ren,0,0,0,255);SDL_RenderClear(ren);
            if(!SDL_RenderTextureRotated(ren,views[0].image,zoom?&crop:NULL,&box,0,NULL,SDL_FLIP_VERTICAL) ||
               (!hidden && !compare_tools(ren,dst,boxes,views,cursor,zoom,alternate)) ||
               (picker>=0 && !compare_choices(ren,boxes,choices,mode,picker))){result=-1;break;}
            SDL_RenderPresent(ren);
            fprintf(stderr,"appearance inspect=%d hidden=%d zoom=%d focus=%d texture=%d\n",
                    look,hidden,zoom,cursor,mode);
            changed=0;
        }
        fc_pad_pump(FC_PAD_PANEL);
        if(pad!=fc_pad_connected()){
            pad=fc_pad_connected();
            if(!pad)panel_pad_hints=0;
            changed=1;
        }
        if(drive_panel && !drive_panel())break;
        SDL_Event e;
        if(!panel_wait(&e))continue;
        if(panel_hint_change(&e))changed=1;
        if(e.type==SDL_EVENT_QUIT || e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED){
            hle_post_message(hle_first_hwnd(),0x10,0,0);break;
        }
        if(e.type==SDL_EVENT_WINDOW_RESIZED || e.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
            e.type==SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED || e.type==SDL_EVENT_WINDOW_EXPOSED)changed=1;
        if(picker>=0){
            int choice=-1;
            if(e.type==SDL_EVENT_MOUSE_MOTION){
                int i=compare_hit(win,choices,FC_TEXTURE_CHOICES,e.motion.x,e.motion.y,rw,rh);
                if(i>=0 && i!=picker){picker=i;changed=1;}
                continue;
            }
            if(e.type==SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button==SDL_BUTTON_LEFT){
                choice=compare_hit(win,choices,FC_TEXTURE_CHOICES,e.button.x,e.button.y,rw,rh);
            }else if(e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat){
                SDL_Scancode key=e.key.scancode;
                if(panel_alt_shortcut(&e.key))continue;
                if(key==SDL_SCANCODE_LEFT || key==SDL_SCANCODE_UP ||
                   key==SDL_SCANCODE_RIGHT || key==SDL_SCANCODE_DOWN){
                    int next=key==SDL_SCANCODE_RIGHT || key==SDL_SCANCODE_DOWN;
                    picker=(picker+(next?1:FC_TEXTURE_CHOICES-1))%FC_TEXTURE_CHOICES;
                    changed=1;
                    continue;
                }
                if(key==SDL_SCANCODE_RETURN || key==SDL_SCANCODE_KP_ENTER)choice=picker;
                else if(key!=SDL_SCANCODE_ESCAPE)continue;
            }else if(e.type!=SDL_EVENT_MOUSE_BUTTON_DOWN || e.button.button!=SDL_BUTTON_RIGHT)continue;
            if(choice>=0){
                mode=fc_texture_choices[choice];
                if(mode!=FC_TEXTURE_ORIGINAL)trial=mode;
            }
            picker=-1;
            changed=1;
            fc_panel_click();
            continue;
        }
        int action=-1,direction=1;
        if(e.type==SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button==SDL_BUTTON_RIGHT)action=KEEP;
        if(e.type==SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button==SDL_BUTTON_LEFT){
            action=hidden?-1:compare_hit(win,boxes,TOOLS,e.button.x,e.button.y,rw,rh);
            if(action<0)action=HIDE;
            if(action==TEXTURE_LABEL || action==MODE){
                picker=SDL_max(0,fc_texture_choice_index(mode));
                cursor=MODE;
                changed=1;
                fc_panel_click();
                continue;
            }
        }
        if(e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat){
            SDL_Scancode k=e.key.scancode;
            if(panel_alt_shortcut(&e.key))continue;
            switch(k){
            case SDL_SCANCODE_ESCAPE:case SDL_SCANCODE_RETURN:case SDL_SCANCODE_KP_ENTER:
                action=KEEP;break;
            case SDL_SCANCODE_G:action=GLOWS;break;
            case SDL_SCANCODE_L:action=LIGHTS;break;
            case SDL_SCANCODE_U:action=UNITS;break;
            case SDL_SCANCODE_B:action=WALLS;break;
            case SDL_SCANCODE_F:action=FIRE;break;
            case SDL_SCANCODE_R:action=UNDO;break;
            case SDL_SCANCODE_SPACE:action=HIDE;break;
            case SDL_SCANCODE_S:action=SHADOWS;break;
            case SDL_SCANCODE_T:action=FILTER;break;
            case SDL_SCANCODE_X:action=MODE;direction=(e.key.mod&SDL_KMOD_SHIFT)?-1:1;break;
            case SDL_SCANCODE_V:action=SWAP;break;
            case SDL_SCANCODE_M:action=MSAA;break;
            case SDL_SCANCODE_Z:action=ZOOM;break;
            case SDL_SCANCODE_TAB:action=PRESET;break;
            case SDL_SCANCODE_UP:case SDL_SCANCODE_DOWN:
                do cursor=(cursor+(k==SDL_SCANCODE_DOWN?1:TOOLS-1))%TOOLS;
                while(cursor==TEXTURE_LABEL || cursor==KEEP);
                hidden=0;changed=1;break;
            case SDL_SCANCODE_LEFT:case SDL_SCANCODE_RIGHT:
                action=cursor;direction=k==SDL_SCANCODE_LEFT?-1:1;break;
            default:break;
            }
        }
        if(action<0)continue;
        if(action==WALLS && !fc_light_receivers(look))continue;
        if(action==KEEP){fc_panel_click();*appearance=look;*texture=mode;result=1;break;}
        fc_look_adjust(compare_action[action],direction,views[0].unavailable,&look,&mode);
        if(action==UNDO){
            look=*appearance;
            mode=*texture;
            trial=mode?mode:FC_TEXTURE_4X;
        }
        if(action==MODE || action==SWAP)cursor=action;
        if(action==SWAP)mode=alternate;
        if(mode!=FC_TEXTURE_ORIGINAL)trial=mode;
        if(action==ZOOM)zoom=!zoom;
        if(action==HIDE)hidden=!hidden;
        /* An unavailable MSAA target can be switched off but not on. */
        if(action!=MSAA || look!=views[0].look)fc_panel_click();
        changed=1;
    }
    if(old)SDL_ShowCursor();else SDL_HideCursor();
    SDL_SetRenderDrawColor(ren,red,green,blue,alpha);
    for(int i=0;i<2;i++)SDL_DestroyTexture(views[i].image);
    fc_pad_pump(FC_PAD_OFF);
    fprintf(stderr,"appearance comparison %s look=%d texture=%d\n",
            result<0?"failed":result?"keep":"cancel",look,mode);
    return result;
}
