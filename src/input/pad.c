#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include "pad.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define PAD_TAG 0xfc0a0001u
#define PRESS 8192
#define TILT_PRESS 16384
#ifdef _WIN32
int fc_pad_prepare_drivers(void){
    HMODULE ntdll=GetModuleHandleW(L"ntdll.dll");
    int wine=ntdll && GetProcAddress(ntdll,"wine_get_version")!=NULL;
    /* On Proton a WGI device-added callback can wait for SDL's joystick
     * lock while its owner is waiting inside XInput. This hint covers
     * both WGI subscriptions in SDL 2.32.10. Preserve explicit settings
     * and leave Raw Input, its XInput correlation and XInput available. */
    if(wine)SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_WGI,"0",SDL_HINT_DEFAULT);
    return wine;
}
#endif

/* SDL needs an open controller to report activity. A keyboard or
 * receiver can expose a perfectly valid but silent gamepad interface.
 * Auto listens to other mapped devices without mixing their inputs. */
typedef struct standby_pad {
    struct standby_pad *next;
    SDL_GameController *controller;
    SDL_JoystickID instance;
    int ready;
} standby_pad;
static struct {
    SDL_Window *window;
    SDL_GameController *controller;
    standby_pad *others;
    SDL_JoystickID instance;
    Uint32 window_id, last, actions, scan_time;
    SDL_SpinLock lock;
    Sint16 axis[SDL_CONTROLLER_AXIS_MAX];
    Uint8 button[SDL_CONTROLLER_BUTTON_MAX];
    Uint8 key[SDL_NUM_SCANCODES];
    int enabled, focused, rescan, removed, refresh, reset, click;
    enum FcPadGate gate;
    int other_input,other_reset;
    int mouse_x,mouse_y,mouse_moved;
    int horizontal, vertical, right_horizontal, right_vertical;
    int lt, rt, tilt, navigate;
    enum FcPadConfirm confirm;
    double x,y;
    fc_pad_mode mode;
} pad;
static int requested,direct;
static SDL_JoystickID choice=FC_PAD_AUTO;
static fc_pad_layout layout=FC_PAD_LAYOUT_DEFAULT;
static int key_event(SDL_Scancode code,int down) {
    SDL_Event e;SDL_zero(e);e.type=down?SDL_KEYDOWN:SDL_KEYUP;
    e.key.windowID=pad.window_id;e.key.state=down?SDL_PRESSED:SDL_RELEASED;
    e.key.keysym.scancode=code;e.key.keysym.sym=SDL_GetKeyFromScancode(code);
    e.key.keysym.unused=PAD_TAG;return SDL_PushEvent(&e)==1;
}
static int click_event(int down) {
    SDL_Event e;SDL_zero(e);e.type=down?SDL_MOUSEBUTTONDOWN:SDL_MOUSEBUTTONUP;
    e.button.windowID=pad.window_id;e.button.which=PAD_TAG;e.button.button=SDL_BUTTON_LEFT;
    e.button.state=down?SDL_PRESSED:SDL_RELEASED;e.button.clicks=1;
    e.button.x=(int)pad.x;e.button.y=(int)pad.y;return SDL_PushEvent(&e)==1;
}
int fc_pad_sent_key(const SDL_KeyboardEvent *key){
    return key->keysym.unused==PAD_TAG;
}
int fc_pad_sent_press(const SDL_Event *e) {
    return (e->type==SDL_KEYDOWN && fc_pad_sent_key(&e->key)) ||
           (e->type==SDL_MOUSEBUTTONDOWN && e->button.which==PAD_TAG);
}
int fc_pad_shared_release(const SDL_KeyboardEvent *key,int held){
    /* pad.key describes events already sent, including ones still queued.
       Track the two sources in dispatch order instead. The keyboard may
       be held before a pad connects or through a setup-to-play change. */
    static Uint8 sources[SDL_NUM_SCANCODES];
    unsigned code=key->keysym.scancode;
    if(code>=SDL_NUM_SCANCODES)return 0;
    Uint8 source=fc_pad_sent_key(key)?2:1;
    /* A modal panel, movie or focus loss may have cleared both sources
       and consumed a release without routing it through the presenter. */
    if(!held)sources[code]=0;
    if(key->type==SDL_KEYDOWN){
        sources[code]|=source;
        return 0;
    }
    sources[code]&=~source;
    return sources[code]!=0;
}
/* Remove only queued adapter presses when input ownership changes. An old
 * gameplay arrow or Return must not become a fresh panel action. Physical
 * keyboard/Steam Input events and all releases remain in their original queue. */
static int keep_transition_event(void *unused,SDL_Event *e) {
    (void)unused;
    return !fc_pad_sent_press(e);
}
static void discard_old_presses(void) {SDL_FilterEvents(keep_transition_event,NULL);}
static void release_all(void) {
    pad.actions=0;
    pad.confirm=FC_CONFIRM_RELEASED;
    for(int i=0;i<SDL_NUM_SCANCODES;i++) if(pad.key[i] && key_event((SDL_Scancode)i,0)) pad.key[i]=0;
    if(pad.click && click_event(0)) pad.click=0;
    pad.horizontal=pad.vertical=pad.lt=pad.rt=pad.tilt=0;
    pad.right_horizontal=pad.right_vertical=0;
}
static void disarm(void){
    release_all();
    discard_old_presses();
    pad.gate=WAIT_NEUTRAL;
    for(standby_pad *p=pad.others;p;p=p->next)p->ready=0;
}
static int watch(void *unused,SDL_Event *e) {
    (void)unused;
    SDL_AtomicLock(&pad.lock);
    if(e->type==SDL_CONTROLLERDEVICEADDED || e->type==SDL_CONTROLLERSTEAMHANDLEUPDATED)pad.rescan=1;
    else if(e->type==SDL_CONTROLLERDEVICEREMOVED){
        pad.rescan=1;
        if(e->cdevice.which==pad.instance)pad.removed=1;
    }else if(e->type==SDL_CONTROLLERDEVICEREMAPPED){
        pad.rescan=1;
        if(e->cdevice.which==pad.instance){pad.reset=1;pad.refresh=1;}
        else pad.other_reset=1;
    }else if(e->type==SDL_CONTROLLERAXISMOTION && e->caxis.axis<SDL_CONTROLLER_AXIS_MAX){
        if(e->caxis.which==pad.instance)pad.axis[e->caxis.axis]=e->caxis.value;
        else pad.other_input=1;
    }else if((e->type==SDL_CONTROLLERBUTTONDOWN || e->type==SDL_CONTROLLERBUTTONUP) &&
             e->cbutton.button<SDL_CONTROLLER_BUTTON_MAX){
        if(e->cbutton.which==pad.instance)pad.button[e->cbutton.button]=e->cbutton.state==SDL_PRESSED;
        else pad.other_input=1;
    }else if(e->type==SDL_WINDOWEVENT && e->window.windowID==pad.window_id) {
        if(e->window.event==SDL_WINDOWEVENT_FOCUS_LOST) {pad.focused=0;pad.reset=1;}
        if(e->window.event==SDL_WINDOWEVENT_FOCUS_GAINED) {pad.focused=1;pad.reset=1;pad.refresh=1;}
    } else if(e->type==SDL_MOUSEMOTION && e->motion.windowID==pad.window_id && e->motion.which!=PAD_TAG) {
        pad.mouse_x=e->motion.x;pad.mouse_y=e->motion.y;pad.mouse_moved=1;
    }
    SDL_AtomicUnlock(&pad.lock);return 1;
}
static void read_state(SDL_GameController *c,Sint16 *axis,Uint8 *button){
    for(int i=0;i<SDL_CONTROLLER_AXIS_MAX;i++)axis[i]=SDL_GameControllerGetAxis(c,(SDL_GameControllerAxis)i);
    for(int i=0;i<SDL_CONTROLLER_BUTTON_MAX;i++)button[i]=SDL_GameControllerGetButton(c,(SDL_GameControllerButton)i);
}
static void seed(void) {
    Sint16 axis[SDL_CONTROLLER_AXIS_MAX];Uint8 button[SDL_CONTROLLER_BUTTON_MAX];
    /* Hold the joystick lock through publication so a newer release
     * cannot be overwritten by this snapshot. Always take it before
     * our lock since joystick dispatch can invoke watch. */
    SDL_LockJoysticks();
    read_state(pad.controller,axis,button);
    SDL_AtomicLock(&pad.lock);
    memcpy(pad.axis,axis,sizeof axis);memcpy(pad.button,button,sizeof button);
    SDL_AtomicUnlock(&pad.lock);
    SDL_UnlockJoysticks();
}
static void snapshot(Sint16 *axis,Uint8 *button){
    SDL_AtomicLock(&pad.lock);
    memcpy(axis,pad.axis,sizeof pad.axis);
    memcpy(button,pad.button,sizeof pad.button);
    SDL_AtomicUnlock(&pad.lock);
}
static SDL_JoystickID instance_of(SDL_GameController *c){
    return SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c));
}
static void display_name(char *out,size_t cap,const char *name);
static void log_device(const char *event,SDL_GameController *c){
    char name[32];
    display_name(name,sizeof name,SDL_GameControllerName(c));
    for(char *s=name;*s;s++)if(*s==' ')*s='_';
    fprintf(stderr,"controller connection=%s device=%s type=%d instance=%d name=%s\n",
            event,choice==FC_PAD_AUTO?"auto":"session",(int)SDL_GameControllerGetType(c),
            (int)instance_of(c),name);
}
static SDL_GameController *open_index(int index,SDL_JoystickID id){
    SDL_GameController *c=SDL_GameControllerOpen(index);
    if(!c)return NULL;
    if(instance_of(c)==id && SDL_GameControllerGetAttached(c))return c;
    SDL_GameControllerClose(c);
    return NULL;
}
/* Device indices change on removal, even when two devices have the same
 * name and GUID. Check the instance of the handle actually opened. */
static SDL_GameController *open_device(SDL_JoystickID target){
    for(int i=0;i<SDL_NumJoysticks();i++) if(SDL_IsGameController(i)){
        SDL_JoystickID id=SDL_JoystickGetDeviceInstanceID(i);
        if(id<0 || (target!=FC_PAD_AUTO && id!=target))continue;
        SDL_GameController *c=open_index(i,id);
        if(c)return c;
    }
    return NULL;
}
static void close_others(void){
    while(pad.others){
        standby_pad *p=pad.others;
        pad.others=p->next;
        SDL_GameControllerClose(p->controller);
        SDL_free(p);
    }
}
/* Reconcile by attachment ID on the main thread. SDL indices can move
 * on disconnect and several identical controllers can share one name. */
static void scan_others(void){
    for(standby_pad **link=&pad.others;*link;){
        standby_pad *p=*link;
        if(SDL_GameControllerGetAttached(p->controller)){link=&p->next;continue;}
        *link=p->next;
        fprintf(stderr,"controller connection=standby-lost instance=%d\n",(int)p->instance);
        SDL_GameControllerClose(p->controller);
        SDL_free(p);
    }
    int n=SDL_NumJoysticks();
    for(int i=0;i<n;i++){
        SDL_JoystickID id=SDL_JoystickGetDeviceInstanceID(i);
        if(id<0 || id==pad.instance || !SDL_IsGameController(i))continue;
        standby_pad *p=pad.others;
        while(p && p->instance!=id)p=p->next;
        if(p)continue;
        SDL_GameController *c=open_index(i,id);
        if(!c)continue;
        p=SDL_calloc(1,sizeof *p);
        if(!p){SDL_GameControllerClose(c);continue;}
        p->controller=c;p->instance=id;p->next=pad.others;
        pad.others=p;
        log_device("standby",c);
    }
}
static void open_selected(void){
    if(pad.controller)return;
    pad.scan_time=SDL_GetTicks();
    pad.controller=open_device(choice);
    if(!pad.controller)return;
    SDL_JoystickID id=instance_of(pad.controller);
    SDL_AtomicLock(&pad.lock);
    pad.instance=id;
    SDL_AtomicUnlock(&pad.lock);
    pad.gate=WAIT_NEUTRAL;
    seed();
    log_device("attached",pad.controller);
    if(choice==FC_PAD_AUTO)scan_others();
}
static void close_selected(void){
    close_others();
    SDL_AtomicLock(&pad.lock);
    pad.instance=FC_PAD_AUTO;
    pad.removed=0;
    memset(pad.axis,0,sizeof pad.axis);
    memset(pad.button,0,sizeof pad.button);
    SDL_AtomicUnlock(&pad.lock);
    if(pad.controller)SDL_GameControllerClose(pad.controller);
    pad.controller=NULL;
    pad.navigate=0;
}
int fc_pad_set_layout(const fc_pad_layout *next){
    if(!fc_pad_valid(next))return 0;
    if(fc_pad_same_layout(next,&layout))return 1;
    layout=*next;
    if(pad.enabled && direct)disarm();
    return 1;
}
void fc_pad_get_layout(fc_pad_layout *out){
    if(out)*out=layout;
}
void fc_pad_configure(int use_direct,SDL_JoystickID device){
    int switching=choice!=device;
    if(device<FC_PAD_AUTO || (!switching && direct==!!use_direct))return;
    direct=!!use_direct;
    choice=device;
    if(!pad.enabled)return;
    disarm();
    if(switching){
        close_selected();
        open_selected();
    }else if(pad.controller)seed();
}
int fc_pad_direct(void){return direct;}
static SDL_Scancode report_key=SDL_SCANCODE_F8;
void fc_pad_reserve_f8(int gameplay){
    report_key=gameplay?SDL_SCANCODE_F9:SDL_SCANCODE_F8;
}
SDL_Scancode fc_pad_report_key(void){return report_key;}
int fc_pad_report_shortcut(void){
    return pad.enabled && (!direct || fc_pad_report_chord(&layout));
}
SDL_JoystickID fc_pad_choice(void){return choice;}
Uint32 fc_pad_actions(void){
    if(!pad.enabled || !pad.actions)return 0;
    /* A focus or removal event may arrive between the last SDL pump and
     * a game sample. Never publish a stale held action in that interval. */
    SDL_AtomicLock(&pad.lock);
    int active=pad.focused && !pad.removed && !pad.reset;
    SDL_AtomicUnlock(&pad.lock);
    return active?pad.actions:0;
}
Uint32 fc_pad_actions_for(fc_pad_mode mode){
    return mode==pad.mode?fc_pad_actions():0;
}
void fc_pad_request(int on) { requested=on; }
int fc_pad_enabled(void) { return pad.enabled; }
int fc_pad_init(SDL_Window *window) {
    const char *enabled=SDL_getenv("OPENFC_CONTROLLER");
    if(!requested && (!enabled || strcmp(enabled,"1"))) {fc_pad_shutdown();return 0;}
    if(!window) {fc_pad_shutdown();return -1;}
    /* Acquire an independent SDL reference before releasing the old one.
     * The settings scan, adapter and host can end in any order. */
    if(SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER))return -1;
    fc_pad_shutdown();
    memset(&pad,0,sizeof pad);pad.instance=-1;pad.window=window;pad.window_id=SDL_GetWindowID(window);
    pad.enabled=1;pad.focused=(SDL_GetWindowFlags(window)&SDL_WINDOW_INPUT_FOCUS)!=0;
    int w,h;SDL_GetWindowSize(window,&w,&h);pad.x=w/2.0;pad.y=h/2.0;
    pad.last=SDL_GetTicks();SDL_AddEventWatch(watch,NULL);open_selected();return 1;
}
static int pressed(int value,int held,int press){
    return value>=press || (held && value>press*3/4);
}
static int direction(int value,int held,int press) {
    if(pressed(value,held>0,press))return 1;
    if(pressed(-value,held<0,press))return -1;
    return 0;
}
/* Menus always keep the left pointer and panel navigation. During
 * gameplay only axes with a job can hold focus or take over Auto. */
static int stick_role(int right,int use_direct){
    if(use_direct && (pad.mode==FC_PAD_PLAY || pad.mode==FC_PAD_LOADING))
        return right?layout.right_stick:layout.left_stick;
    return right?FC_STICK_OFF:FC_STICK_CLASSIC;
}
static int stick_busy(unsigned role,int x,int y,int held_x,int held_y,int press){
    return (role!=FC_STICK_OFF && direction(x,held_x,press)) ||
           (fc_stick_moves(role) && direction(y,held_y,press));
}
static int actions_idle(const Sint16 *axis,const Uint8 *button,int use_direct,int active){
    if(pressed(axis[SDL_CONTROLLER_AXIS_TRIGGERRIGHT],active && pad.rt,PRESS))return 0;
    if(use_direct && pressed(axis[SDL_CONTROLLER_AXIS_TRIGGERLEFT],active && pad.lt,PRESS))return 0;
    /* A resting thumb on an unused stick must not keep the pad disarmed. */
    if(use_direct && layout.binding[FC_PAD_OLD_TILT]!=FC_PAD_UNUSED &&
       pressed(abs((int)axis[SDL_CONTROLLER_AXIS_RIGHTX]),active && pad.tilt,TILT_PRESS))return 0;
    for(int i=0;i<SDL_CONTROLLER_BUTTON_MAX;i++)
        if(button[i] && (i<SDL_CONTROLLER_BUTTON_DPAD_UP || i>SDL_CONTROLLER_BUTTON_DPAD_RIGHT))return 0;
    return 1;
}
static int neutral(const Sint16 *axis,const Uint8 *button,int stick,int use_direct,int active) {
    /* A new screen or pad has no held directions. Use the same press
     * boundary as Test Gamepad. For the active pad keep a held turn or
     * trigger until it crosses the game's lower release threshold. */
    return !stick_busy(stick_role(0,use_direct),axis[SDL_CONTROLLER_AXIS_LEFTX],axis[SDL_CONTROLLER_AXIS_LEFTY],
                       active?pad.horizontal:0,active?pad.vertical:0,stick) &&
           !stick_busy(stick_role(1,use_direct),axis[SDL_CONTROLLER_AXIS_RIGHTX],axis[SDL_CONTROLLER_AXIS_RIGHTY],
                       active?pad.right_horizontal:0,active?pad.right_vertical:0,stick) &&
           !button[SDL_CONTROLLER_BUTTON_DPAD_UP] && !button[SDL_CONTROLLER_BUTTON_DPAD_DOWN] &&
           !button[SDL_CONTROLLER_BUTTON_DPAD_LEFT] && !button[SDL_CONTROLLER_BUTTON_DPAD_RIGHT] &&
           actions_idle(axis,button,use_direct,active);
}
/* Use a firmer threshold to change devices than to move with the one
 * already in use. Guide belongs to the overlay. In Test Gamepad only
 * Start on the displayed pad can exit the tester. */
static int deliberate(const Sint16 *axis,const Uint8 *button,int use_direct){
    /* A can confirm an Unmap button and Y can clear a row. In the
     * editor require navigation alone to change the active controller. */
    int move=stick_busy(stick_role(0,use_direct),axis[SDL_CONTROLLER_AXIS_LEFTX],axis[SDL_CONTROLLER_AXIS_LEFTY],
                        0,0,TILT_PRESS);
    if(pad.mode==FC_PAD_REMAP){
        for(int i=0;i<SDL_CONTROLLER_BUTTON_DPAD_UP;i++)if(button[i])return 0;
        return move || button[SDL_CONTROLLER_BUTTON_DPAD_UP] || button[SDL_CONTROLLER_BUTTON_DPAD_DOWN] ||
               button[SDL_CONTROLLER_BUTTON_DPAD_LEFT] || button[SDL_CONTROLLER_BUTTON_DPAD_RIGHT];
    }
    for(int i=0;i<=SDL_CONTROLLER_BUTTON_DPAD_RIGHT;i++){
        if(i==SDL_CONTROLLER_BUTTON_GUIDE || (i==SDL_CONTROLLER_BUTTON_START && pad.mode==FC_PAD_TEST))continue;
        if(button[i])return 1;
    }
    if(move || axis[SDL_CONTROLLER_AXIS_TRIGGERRIGHT]>=TILT_PRESS ||
       (use_direct && axis[SDL_CONTROLLER_AXIS_TRIGGERLEFT]>=TILT_PRESS))return 1;
    int role=stick_role(1,use_direct);
    if(pad.mode==FC_PAD_TEST)role=FC_STICK_CLASSIC;
    else if(use_direct && layout.binding[FC_PAD_OLD_TILT]!=FC_PAD_UNUSED)role=FC_STICK_TURN;
    return stick_busy(role,axis[SDL_CONTROLLER_AXIS_RIGHTX],axis[SDL_CONTROLLER_AXIS_RIGHTY],0,0,TILT_PRESS);
}
/* Merely connecting another controller must never change which one
 * can edit bindings. Wait for deliberate input without mixing streams. */
static int follow_input(int idle,int stick,int use_direct,int reset){
    standby_pad *next=NULL;
    int eligible=idle || pad.gate==WAIT_NEUTRAL;
    for(standby_pad *p=pad.others;p;p=p->next){
        Sint16 axis[SDL_CONTROLLER_AXIS_MAX];Uint8 button[SDL_CONTROLLER_BUTTON_MAX];
        read_state(p->controller,axis,button);
        if(reset)p->ready=0;
        if(deliberate(axis,button,use_direct)){
            if(p->ready && eligible && !next)next=p;
            /* A press made while another pad was busy must not fire later. */
            p->ready=0;
        }else if(neutral(axis,button,stick,use_direct,0))p->ready=1;
    }
    if(!next || !SDL_GameControllerGetAttached(next->controller))return 0;
    release_all();
    discard_old_presses();
    SDL_GameController *old=pad.controller;
    pad.controller=next->controller;
    SDL_AtomicLock(&pad.lock);
    SDL_JoystickID previous=pad.instance;
    pad.instance=next->instance;
    SDL_AtomicUnlock(&pad.lock);
    next->controller=old;
    next->instance=previous;
    next->ready=idle;
    /* This pad has already passed its neutral gate. Use the first press. */
    pad.gate=ARMED;
    seed();
    log_device("active",pad.controller);
    return 1;
}
/* This is the order in saved profiles. Taps in the editor, preview
 * indicators and held gameplay input share one physical button table. */
static const int physical[]={
    [FC_PAD_A]=SDL_CONTROLLER_BUTTON_A,[FC_PAD_B]=SDL_CONTROLLER_BUTTON_B,
    [FC_PAD_X]=SDL_CONTROLLER_BUTTON_X,[FC_PAD_Y]=SDL_CONTROLLER_BUTTON_Y,
    [FC_PAD_LB]=SDL_CONTROLLER_BUTTON_LEFTSHOULDER,[FC_PAD_RB]=SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
    [FC_PAD_LT]=-1,[FC_PAD_RT]=-1,[FC_PAD_BACK]=SDL_CONTROLLER_BUTTON_BACK,[FC_PAD_OLD_TILT]=-1,
    [FC_PAD_L3]=SDL_CONTROLLER_BUTTON_LEFTSTICK,[FC_PAD_R3]=SDL_CONTROLLER_BUTTON_RIGHTSTICK
};
_Static_assert(SDL_arraysize(physical)==FC_PAD_CONTROLS,"missing physical control");
static unsigned held_controls(const Uint8 *button,int lt,int rt,int tilt){
    unsigned held=(lt?1u<<FC_PAD_LT:0)|(rt?1u<<FC_PAD_RT:0)|(tilt?1u<<FC_PAD_OLD_TILT:0);
    for(unsigned i=0;i<SDL_arraysize(physical);i++)
        if(physical[i]>=0 && button[physical[i]])held|=1u<<i;
    return held;
}
/* Both live movement and the limited first sample use the same
   published word. Escape remains a host key. */
static Uint32 play_actions(const Uint8 *button,int movement_only){
    Uint32 movement=fc_directions(button[SDL_CONTROLLER_BUTTON_DPAD_LEFT],button[SDL_CONTROLLER_BUTTON_DPAD_RIGHT],
                                  button[SDL_CONTROLLER_BUTTON_DPAD_UP],button[SDL_CONTROLLER_BUTTON_DPAD_DOWN]);
    movement|=fc_stick_movement(layout.left_stick,pad.horizontal,pad.vertical);
    movement|=fc_stick_movement(layout.right_stick,pad.right_horizontal,pad.right_vertical);
    unsigned held=held_controls(button,pad.lt,pad.rt,pad.tilt);
    return fc_pad_combine(movement,movement_only?0:fc_pad_buttons(&layout,held));
}
void fc_pad_menu_focus(int navigate){
    pad.navigate=!!navigate;
}
static void move_menu_pointer(Uint32 elapsed) {
    double dx=pad.horizontal,dy=pad.vertical;
    if(!elapsed || (!dx && !dy))return;
    if(dx && dy){dx*=0.7071067811865475;dy*=0.7071067811865475;}

    /* Cross the fitted menu at the same rate on a 4K desktop.
       Keep fractions even when the pointer stays on its current pixel. */
    int width,height;
    SDL_GetWindowSize(pad.window,&width,&height);
    int oldx=(int)pad.x,oldy=(int)pad.y;
    double step=SDL_min(width*0.75,height)*0.625*elapsed/1000.0;
    pad.x+=dx*step;
    pad.y+=dy*step;
    if(pad.x<0)pad.x=0;
    if(pad.y<0)pad.y=0;
    if(pad.x>width-1)pad.x=width>0?width-1:0;
    if(pad.y>height-1)pad.y=height>0?height-1:0;
    if((int)pad.x==oldx && (int)pad.y==oldy)return;

    SDL_WarpMouseInWindow(pad.window,(int)pad.x,(int)pad.y);
    SDL_Event e;
    SDL_zero(e);
    e.type=SDL_MOUSEMOTION;
    e.motion.windowID=pad.window_id;
    e.motion.which=PAD_TAG;
    e.motion.x=(int)pad.x;
    e.motion.y=(int)pad.y;
    e.motion.xrel=e.motion.x-oldx;
    e.motion.yrel=e.motion.y-oldy;
    SDL_PushEvent(&e);
}

static void menu_input(const Uint8 *button,Uint32 elapsed,Uint8 *want) {
    want[SDL_SCANCODE_UP]=button[SDL_CONTROLLER_BUTTON_DPAD_UP];
    want[SDL_SCANCODE_DOWN]=button[SDL_CONTROLLER_BUTTON_DPAD_DOWN];
    want[SDL_SCANCODE_LEFT]=button[SDL_CONTROLLER_BUTTON_DPAD_LEFT];
    want[SDL_SCANCODE_RIGHT]=button[SDL_CONTROLLER_BUTTON_DPAD_RIGHT];

    /* The stick can still move the pointer while a D-pad direction
       gives keyboard navigation priority for the next confirmation. */
    if(want[SDL_SCANCODE_UP] || want[SDL_SCANCODE_DOWN] ||
       want[SDL_SCANCODE_LEFT] || want[SDL_SCANCODE_RIGHT])pad.navigate=1;
    else if(pad.horizontal || pad.vertical)pad.navigate=0;
    move_menu_pointer(elapsed);
    pad.confirm=fc_pad_confirm(pad.confirm,button[SDL_CONTROLLER_BUTTON_A],pad.navigate);
    want[SDL_SCANCODE_RETURN]=pad.confirm==FC_CONFIRM_RETURN;
    int click=pad.confirm==FC_CONFIRM_CLICK;
    if(click!=pad.click && click_event(click))pad.click=click;
}

static void send_pad_input(fc_pad_mode mode,const Uint8 *button,Uint32 elapsed) {
    Uint8 want[SDL_NUM_SCANCODES]={0};
    int playing=mode==FC_PAD_PLAY;
    if(mode==FC_PAD_SETUP)want[SDL_SCANCODE_EXECUTE]=button[SDL_CONTROLLER_BUTTON_START];
    want[SDL_SCANCODE_ESCAPE]=(mode!=FC_PAD_SETUP && button[SDL_CONTROLLER_BUTTON_START]) ||
                              (!playing && button[SDL_CONTROLLER_BUTTON_B]);
    /* No wait for the other click. Bound clicks always act immediately. */
    if(playing && fc_pad_report_shortcut())
        want[report_key]=button[SDL_CONTROLLER_BUTTON_LEFTSTICK] &&
                              button[SDL_CONTROLLER_BUTTON_RIGHTSTICK];
    if(mode==FC_PAD_RESULTS){
        if(direct){
            unsigned held=held_controls(button,pad.lt,pad.rt,pad.tilt);
            pad.actions=fc_pad_board_action(&layout,held);
            /* A remapped B must never post both a board action and Escape. */
            if(pad.actions)want[SDL_SCANCODE_ESCAPE]=button[SDL_CONTROLLER_BUTTON_START];
        }else{
            want[SDL_SCANCODE_TAB]=button[SDL_CONTROLLER_BUTTON_Y];
            want[SDL_SCANCODE_E]=button[SDL_CONTROLLER_BUTTON_BACK];
        }
    }else if(mode==FC_PAD_PLAY && direct){
        pad.actions=play_actions(button,0);
    }else if(mode==FC_PAD_MENU || mode==FC_PAD_SETUP) {
        menu_input(button,elapsed,want);
    } else {
        int left=pad.horizontal<0 || button[SDL_CONTROLLER_BUTTON_DPAD_LEFT];
        int right=pad.horizontal>0 || button[SDL_CONTROLLER_BUTTON_DPAD_RIGHT];
        int up=pad.vertical<0 || button[SDL_CONTROLLER_BUTTON_DPAD_UP];
        int down=pad.vertical>0 || button[SDL_CONTROLLER_BUTTON_DPAD_DOWN];
        if(left&&right)left=right=0;
        if(up&&down)up=down=0;
        want[SDL_SCANCODE_LEFT]=(Uint8)left;want[SDL_SCANCODE_RIGHT]=(Uint8)right;
        want[SDL_SCANCODE_UP]=(Uint8)up;want[SDL_SCANCODE_DOWN]=(Uint8)down;
        if(mode==FC_PAD_PANEL || mode==FC_PAD_REMAP){
            want[SDL_SCANCODE_RETURN]=button[SDL_CONTROLLER_BUTTON_A];
            if(mode==FC_PAD_REMAP)want[SDL_SCANCODE_DELETE]=button[SDL_CONTROLLER_BUTTON_Y];
        }
        else {
            want[SDL_SCANCODE_Q]=button[SDL_CONTROLLER_BUTTON_LEFTSHOULDER];
            want[SDL_SCANCODE_W]=button[SDL_CONTROLLER_BUTTON_RIGHTSHOULDER];
            want[SDL_SCANCODE_A]=button[SDL_CONTROLLER_BUTTON_A];
            want[SDL_SCANCODE_SPACE]=button[SDL_CONTROLLER_BUTTON_B];
            want[SDL_SCANCODE_Z]=button[SDL_CONTROLLER_BUTTON_X] || pad.rt;
            want[SDL_SCANCODE_TAB]=button[SDL_CONTROLLER_BUTTON_Y];
            want[SDL_SCANCODE_E]=button[SDL_CONTROLLER_BUTTON_BACK];
        }
    }
    /* Track only events the queue accepted. Retry a filtered transition
       on the next sample if it is still needed. */
    for(int i=0;i<SDL_NUM_SCANCODES;i++){
        if(want[i]!=pad.key[i] && key_event((SDL_Scancode)i,want[i]))pad.key[i]=want[i];
    }
}

static void pump_pad(fc_pad_mode mode,int begin) {
    if(!pad.enabled) return;
    if(mode<FC_PAD_OFF || mode>FC_PAD_LOADING) mode=FC_PAD_OFF;
    SDL_GameControllerUpdate();
    Sint16 axis[SDL_CONTROLLER_AXIS_MAX];Uint8 button[SDL_CONTROLLER_BUTTON_MAX];
    int removed,rescan,refresh,focused,reset,other_input,other_reset;
    SDL_AtomicLock(&pad.lock);
    removed=pad.removed;rescan=pad.rescan;refresh=pad.refresh;focused=pad.focused;reset=pad.reset;
    other_input=pad.other_input;other_reset=pad.other_reset;
    pad.removed=pad.rescan=pad.refresh=pad.reset=pad.other_input=pad.other_reset=0;
    if(pad.mouse_moved) {pad.x=pad.mouse_x;pad.y=pad.mouse_y;pad.mouse_moved=0;}
    SDL_AtomicUnlock(&pad.lock);
    if(reset) {pad.gate=WAIT_NEUTRAL;discard_old_presses();}
    if(removed || (pad.controller && !SDL_GameControllerGetAttached(pad.controller))) {
        fprintf(stderr,"controller connection=lost device=%s\n",choice==FC_PAD_AUTO?"auto":"session");
        disarm();
        close_selected();
    }
    /* An explicit choice has no substitute. Listen for new devices even
     * with Auto already connected. Retain the slow missed-event check. */
    if(choice==FC_PAD_AUTO && (rescan || removed || SDL_GetTicks()-pad.scan_time>=1000)){
        pad.scan_time=SDL_GetTicks();
        if(!pad.controller)open_selected();
        else scan_others();
        other_input=1;
    }
    if(refresh && pad.controller) seed();
    snapshot(axis,button);
    Uint32 now=SDL_GetTicks(),elapsed=now-pad.last;pad.last=now;if(elapsed>50) elapsed=50;
    if(mode!=pad.mode || begin) {
        enum FcPadGate next=fc_pad_transition(pad.gate,direct,pad.mode,mode,begin);
        disarm();
        pad.mode=mode;
        pad.gate=next;
        reset=1;
        if(mode==FC_PAD_SETUP)pad.navigate=1;
    }
    if(!focused || !pad.controller || mode==FC_PAD_OFF) {release_all();pad.gate=WAIT_NEUTRAL;return;}
    int stick=direct?(32768*layout.deadzone+99)/100:PRESS;
    int idle=neutral(axis,button,stick,direct,pad.gate!=WAIT_NEUTRAL);
    /* A switch back from a fixed device needs a neutral sample from
     * every pad, even if none sent events while the selection changed. */
    if(pad.others && (other_input || reset || pad.gate!=ARMED) &&
       follow_input(idle,stick,direct,reset || other_reset))
        snapshot(axis,button);
    if(pad.gate==WAIT_NEUTRAL || (pad.gate==MOVEMENT_ONLY && mode!=FC_PAD_PLAY)){
        release_all();
        if(idle)pad.gate=ARMED;
        return;
    }
    if(mode==FC_PAD_TEST || mode==FC_PAD_LOADING)return;
    pad.horizontal=direction(axis[SDL_CONTROLLER_AXIS_LEFTX],pad.horizontal,stick);
    pad.vertical=direction(axis[SDL_CONTROLLER_AXIS_LEFTY],pad.vertical,stick);
    pad.rt=pressed(axis[SDL_CONTROLLER_AXIS_TRIGGERRIGHT],pad.rt,PRESS);
    if((mode==FC_PAD_PLAY || mode==FC_PAD_RESULTS) && direct){
        pad.lt=pressed(axis[SDL_CONTROLLER_AXIS_TRIGGERLEFT],pad.lt,PRESS);
        pad.right_horizontal=direction(axis[SDL_CONTROLLER_AXIS_RIGHTX],pad.right_horizontal,stick);
        pad.right_vertical=direction(axis[SDL_CONTROLLER_AXIS_RIGHTY],pad.right_vertical,stick);
        /* Pre-role profiles used either sign as the same button. */
        pad.tilt=layout.binding[FC_PAD_OLD_TILT]!=FC_PAD_UNUSED &&
                 pressed(abs((int)axis[SDL_CONTROLLER_AXIS_RIGHTX]),pad.tilt,TILT_PRESS);
    }
    if(pad.gate==MOVEMENT_ONLY){
        /* A/Start can still be down from launch. Keep all shortcuts and
         * mapped actions quiet until released, even while walking. */
        if(!actions_idle(axis,button,1,1)){
            pad.actions=play_actions(button,1);
            return;
        }
        pad.gate=ARMED;
    }
    send_pad_input(mode,button,elapsed);
}
void fc_pad_pump(fc_pad_mode mode){pump_pad(mode,0);}
void fc_pad_begin_play(void){pump_pad(FC_PAD_PLAY,1);}
int fc_pad_connected(void) {return pad.enabled && pad.controller && SDL_GameControllerGetAttached(pad.controller);}
void fc_pad_shutdown(void) {
    if(!pad.enabled) return;
    SDL_DelEventWatch(watch,NULL);release_all();discard_old_presses();
    close_selected();
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    memset(&pad,0,sizeof pad);pad.instance=-1;
}

/* The Controls draft may inspect a different pad, or inspect a pad with
 * gameplay input disabled. Own a separate reference and never install a
 * watcher, route input, or change the player's selection from this path. */
static struct {
    int active;
    SDL_JoystickID target;
    SDL_GameController *controller;
} scan;
int fc_pad_scan_begin(void){
    if(!scan.active && SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER))return 0;
    scan.active=1;
    return 1;
}
void fc_pad_scan_end(void){
    if(!scan.active)return;
    if(scan.controller)SDL_GameControllerClose(scan.controller);
    memset(&scan,0,sizeof scan);
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
}
typedef struct {
    int count,ordinal;
    SDL_JoystickID id,previous,next;
} device_list;
/* One snapshot for names, ordinals and cycling. Include only devices that
 * the adapter can map. Auto precedes the first and follows the last. */
static device_list devices(SDL_JoystickID target,int ordinal){
    device_list list={0,0,FC_PAD_AUTO,FC_PAD_AUTO,FC_PAD_AUTO};
    if(!scan.active && !pad.enabled)return list;
    SDL_JoystickID last=FC_PAD_AUTO;
    SDL_LockJoysticks();
    int n=SDL_NumJoysticks();
    for(int i=0;i<n;i++)if(SDL_IsGameController(i)){
        SDL_JoystickID id=SDL_JoystickGetDeviceInstanceID(i);
        if(id<0)continue;
        if(++list.count==ordinal)list.id=id;
        if(id==target){
            list.ordinal=list.count;
            list.previous=last;
        }
        if(last==target)list.next=id;
        last=id;
    }
    SDL_UnlockJoysticks();
    if(target==FC_PAD_AUTO)list.previous=last;
    return list;
}
int fc_pad_count(void){return devices(FC_PAD_AUTO,0).count;}
SDL_JoystickID fc_pad_device(int ordinal){return devices(FC_PAD_AUTO,ordinal).id;}
SDL_JoystickID fc_pad_cycle(SDL_JoystickID device,int dir){
    if(!dir)return device;
    device_list list=devices(device,0);
    return dir<0?list.previous:list.next;
}
/* The panel's bitmap font only has a small uppercase ASCII alphabet. Keep
 * device names on one line and do not let names supply UI control glyphs. */
static void display_name(char *out,size_t cap,const char *name){
    size_t n=0;
    for(;name && *name && n+1<cap;name++){
        unsigned char c=(unsigned char)*name;
        if(c>='a' && c<='z')c-='a'-'A';
        if((c>='A' && c<='Z') || (c>='0' && c<='9') || c=='-' || c=='.' || c=='/')
            out[n++]=(char)c;
        else if(n && out[n-1]!=' ')out[n++]=' ';
    }
    if(n && out[n-1]==' ')n--;
    out[n]=0;
    if(!n)SDL_strlcpy(out,"GAMEPAD",cap);
}
static void indicator(fc_pad_info *info,const char *label){
    size_t n=strlen(info->input);
    if(!label || n+(n?2:0)+strlen(label)>=sizeof info->input)return;
    if(n){info->input[n++]=' ';info->input[n++]=' ';}
    strcpy(info->input+n,label);
}
static void display_input(fc_pad_info *info,SDL_GameController *controller,int deadzone,int right_role,fc_pad_meter *meter){
    static const char *const labels[SDL_CONTROLLER_BUTTON_MAX]={
        "A","B","X","Y","BACK","GUIDE","START","L3","R3","LB","RB",
        "D-PAD UP","D-PAD DOWN","D-PAD LEFT","D-PAD RIGHT",
        "MISC","PADDLE 1","PADDLE 2","PADDLE 3","PADDLE 4","TOUCHPAD"
    };
    static const char *const axes[SDL_CONTROLLER_AXIS_MAX][2]={
        {"STICK LEFT","STICK RIGHT"},{"STICK UP","STICK DOWN"},
        {"RIGHT STICK LEFT","RIGHT STICK RIGHT"},{"RIGHT STICK UP","RIGHT STICK DOWN"},
        {NULL,"LT"},{NULL,"RT"}
    };
    info->input[0]=0;
    Uint8 button[SDL_CONTROLLER_BUTTON_MAX];
    int axis[SDL_CONTROLLER_AXIS_MAX];
    for(int i=0;i<SDL_CONTROLLER_BUTTON_MAX;i++){
        button[i]=SDL_GameControllerGetButton(controller,(SDL_GameControllerButton)i);
        if(button[i]){
            if(i<32)info->buttons|=1u<<i;
            indicator(info,labels[i]);
        }
    }
    for(int i=0;i<SDL_CONTROLLER_AXIS_MAX;i++){
        int value=SDL_GameControllerGetAxis(controller,(SDL_GameControllerAxis)i);
        info->percent[i]=value*100/32767;
        int press=i>=4?PRESS:i>=2 && right_role==FC_STICK_OFF?TILT_PRESS:(32768*deadzone+99)/100;
        int held=meter?meter->axis[i]:0;
        if(i==SDL_CONTROLLER_AXIS_RIGHTX && right_role==FC_STICK_OFF)
            axis[i]=pressed(abs(value),held,press)?(value>0?1:-1):0;
        else axis[i]=direction(value,held,press);
        if(meter)meter->axis[i]=axis[i];
        if(axis[i])indicator(info,axes[i][value>0]);
    }
    info->held=held_controls(button,axis[SDL_CONTROLLER_AXIS_TRIGGERLEFT]>0,
             axis[SDL_CONTROLLER_AXIS_TRIGGERRIGHT]>0,right_role==FC_STICK_OFF && axis[SDL_CONTROLLER_AXIS_RIGHTX]);
    info->stick_active=(axis[SDL_CONTROLLER_AXIS_LEFTX]?FC_PAD_MOVED_X:0) |
                       (axis[SDL_CONTROLLER_AXIS_LEFTY]?FC_PAD_MOVED_Y:0);
    info->right_stick_active=(axis[SDL_CONTROLLER_AXIS_RIGHTX]?FC_PAD_MOVED_X:0) |
                             (axis[SDL_CONTROLLER_AXIS_RIGHTY]?FC_PAD_MOVED_Y:0);
    info->horizontal=(button[SDL_CONTROLLER_BUTTON_DPAD_RIGHT] || axis[SDL_CONTROLLER_AXIS_LEFTX]>0)
                    -(button[SDL_CONTROLLER_BUTTON_DPAD_LEFT] || axis[SDL_CONTROLLER_AXIS_LEFTX]<0);
    info->vertical=(button[SDL_CONTROLLER_BUTTON_DPAD_DOWN] || axis[SDL_CONTROLLER_AXIS_LEFTY]>0)
                  -(button[SDL_CONTROLLER_BUTTON_DPAD_UP] || axis[SDL_CONTROLLER_AXIS_LEFTY]<0);
    if(!info->input[0])strcpy(info->input,"NEUTRAL");
}
void fc_pad_describe(SDL_JoystickID device,fc_pad_info *info){
    fc_pad_preview(device,direct?layout.deadzone:25,info);
}
void fc_pad_preview(SDL_JoystickID device,int deadzone,fc_pad_info *info){
    fc_pad_monitor(device,deadzone,direct?layout.right_stick:FC_STICK_OFF,NULL,info);
}
void fc_pad_monitor(SDL_JoystickID device,int deadzone,int right_role,fc_pad_meter *meter,fc_pad_info *info){
    if(!info)return;
    if(deadzone<10 || deadzone>40)deadzone=25;
    *info=(fc_pad_info){.instance=FC_PAD_AUTO,.input="DISCONNECTED"};
    SDL_GameController *c=NULL;
    if(scan.active){
        SDL_GameControllerUpdate();
        SDL_JoystickID target=device;
        if(device==FC_PAD_AUTO && choice==FC_PAD_AUTO && fc_pad_connected())target=pad.instance;
        if(scan.controller && (target!=scan.target || !SDL_GameControllerGetAttached(scan.controller))){
            SDL_GameControllerClose(scan.controller);
            scan.controller=NULL;
        }
        if(!scan.controller)scan.controller=open_device(target);
        scan.target=target;
        c=scan.controller;
    }else if(device==choice && fc_pad_connected())c=pad.controller;
    SDL_JoystickID id=c?instance_of(c):FC_PAD_AUTO;
    device_list list=devices(id,0);
    info->count=list.count;
    if(!c || !list.ordinal || !SDL_GameControllerGetAttached(c)){
        if(meter)*meter=(fc_pad_meter){0};
        return;
    }
    if(meter && (meter->instance!=id || meter->zone!=deadzone || meter->right_role!=right_role))
        *meter=(fc_pad_meter){.instance=id,.zone=deadzone,.right_role=right_role};
    info->connected=1;
    info->instance=id;
    info->ordinal=list.ordinal;
    info->start_held=SDL_GameControllerGetButton(c,SDL_CONTROLLER_BUTTON_START);
    display_name(info->name,sizeof info->name,SDL_GameControllerName(c));
    display_input(info,c,deadzone,right_role,meter);
}

/* The snapshot already accounts for queued presses on this device.
 * Preserve other devices, keyboard, mouse and connection events. */
static int keep_before_capture(void *context,SDL_Event *e){
    const fc_pad_capture *capture=context;
    if(e->type==SDL_CONTROLLERAXISMOTION)return e->caxis.which!=capture->instance;
    if(e->type==SDL_CONTROLLERBUTTONDOWN || e->type==SDL_CONTROLLERBUTTONUP)
        return e->cbutton.which!=capture->instance;
    return 1;
}
int fc_pad_capture_begin(fc_pad_capture *capture,SDL_JoystickID device){
    if(!capture)return 0;
    fc_pad_info info;
    fc_pad_describe(device,&info);
    *capture=(fc_pad_capture){info.instance,info.held&~(1u<<FC_PAD_OLD_TILT),info.start_held};
    if(!info.connected)return 0;
    SDL_FilterEvents(keep_before_capture,capture);
    return 1;
}
int fc_pad_capture_event(fc_pad_capture *capture,const SDL_Event *e){
    if(!capture || !e || capture->instance<0)return FC_PAD_CANCEL;
    SDL_JoystickID id=capture->instance;
    if((e->type==SDL_WINDOWEVENT && e->window.event==SDL_WINDOWEVENT_FOCUS_LOST) ||
       ((e->type==SDL_CONTROLLERDEVICEREMOVED || e->type==SDL_CONTROLLERDEVICEREMAPPED) &&
        e->cdevice.which==id))return FC_PAD_CANCEL;
    int control=-1,down=0;
    if((e->type==SDL_CONTROLLERBUTTONDOWN || e->type==SDL_CONTROLLERBUTTONUP) && e->cbutton.which==id){
        down=e->type==SDL_CONTROLLERBUTTONDOWN;
        if(e->cbutton.button==SDL_CONTROLLER_BUTTON_START){
            int cancel=down && !capture->start_held;
            capture->start_held=down;
            return cancel?FC_PAD_CANCEL:FC_PAD_WAIT;
        }
        for(int i=0;i<FC_PAD_CONTROLS;i++)if(physical[i]==e->cbutton.button)control=i;
    }else if(e->type==SDL_CONTROLLERAXISMOTION && e->caxis.which==id){
        int value=e->caxis.value;
        switch(e->caxis.axis){
        case SDL_CONTROLLER_AXIS_TRIGGERLEFT:control=FC_PAD_LT;break;
        case SDL_CONTROLLER_AXIS_TRIGGERRIGHT:control=FC_PAD_RT;break;
        /* Stick motion has its own screen. Only accept clicks here. */
        default:return FC_PAD_WAIT;
        }
        down=pressed(value,capture->held&(1u<<control),PRESS);
    }
    if(control<0)return FC_PAD_WAIT;
    unsigned bit=1u<<control;
    int fresh=down && !(capture->held&bit);
    if(down)capture->held|=bit;
    else capture->held&=~bit;
    return fresh?control:FC_PAD_WAIT;
}
