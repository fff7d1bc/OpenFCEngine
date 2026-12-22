/* DirectInput reads instantaneous state. Preserve a brief Escape edge between
   publications, without queuing a duplicate key message or holding it across
   a pause. The other controls keep their normal held-key semantics. */
#ifdef FC_DESKTOP_PLAYER
#include "keyboard_state.h"
static int pause_edge, temporary_escape;
static Uint32 game_window_id;
static SDL_atomic_t release_required,window_close_requested;
int fc_window_close_requested(void){return SDL_AtomicGet(&window_close_requested);}
#ifdef FC_COMPILED_BOOT
#include "ui/rewrite_front_wait.h"
/* Run on the window thread, before mouse buttons are folded into three
   guest buttons and before the keyboard loses its repeat flag. */
extern int (*fc_opening_input)(const SDL_Event *);
static struct {
    int active,pressed;
    unsigned count;
    Uint8 held[SDL_NUM_SCANCODES+UINT8_MAX+1];
} opening;

static int opening_input(const SDL_Event *e){
    unsigned id;
    int down,repeat=0;
    if(e->type==SDL_MOUSEBUTTONDOWN || e->type==SDL_MOUSEBUTTONUP){
        if(!e->button.button || (e->button.windowID && e->button.windowID!=game_window_id))return 0;
        id=SDL_NUM_SCANCODES+e->button.button;
        down=e->type==SDL_MOUSEBUTTONDOWN;
    }else if(e->type==SDL_KEYDOWN || e->type==SDL_KEYUP){
        if(e->key.windowID && e->key.windowID!=game_window_id)return 0;
        id=e->key.keysym.scancode;
        if(id!=SDL_SCANCODE_ESCAPE && id!=SDL_SCANCODE_SPACE &&
           id!=SDL_SCANCODE_RETURN && id!=SDL_SCANCODE_KP_ENTER)return 0;
        down=e->type==SDL_KEYDOWN;
        repeat=down && e->key.repeat;
    }else return 0;

    /* Swallow only the matching release and any repeats. The film may
       read a release itself, so a new press always belongs to its screen. */
    if(opening.held[id]){
        if(repeat)return 1;
        opening.held[id]=0;
        if(!--opening.count && !opening.active)fc_opening_input=NULL;
        if(!down)return 1;
    }
    if(!opening.active || !down || repeat || fc_window_close_requested())return 0;
    if(e->type==SDL_KEYDOWN && (e->key.keysym.mod&(KMOD_ALT|KMOD_GUI|KMOD_CTRL)))return 0;
    opening.held[id]=1;
    opening.count++;
    opening.pressed=1;
    return 1;
}
int fc_opening_begin(void){
    /* A viewer acknowledges the first splash pump without taking over
       the viewer's event filter or releasing the controller. */
    if(fc_watching())return !fc_window_close_requested();
    if(!game_window_id || reader.file || fc_window_close_requested())return 0;
    SDL_zero(opening);
    opening.active=1;
    fc_opening_input=opening_input;
    return 1;
}
int fc_opening_pressed(void){
    return (fc_watching() || opening.pressed) && !fc_window_close_requested();
}
void fc_opening_end(void){
    if(fc_watching())return;
    opening.active=0;
    if(!opening.count)fc_opening_input=NULL;
    if(opening.pressed){
        /* Disarm A/B/Start through the existing neutral gate even when
           this installation has no movie and goes straight to the menu. */
        fc_pad_pump(FC_PAD_OFF);
        fprintf(stderr,"opening image dismissed by input\n");
    }
}
#endif
static int SDLCALL watch_focus(void *opaque,SDL_Event *event){
    (void)opaque;
    if(event->type==SDL_WINDOWEVENT && event->window.event==SDL_WINDOWEVENT_FOCUS_LOST)
        SDL_AtomicSet(&release_required,1);
    /* SDL watches can run off the game thread. Only latch intent here.
       The guest must still receive WM_CLOSE and request shutdown. */
    if(event->type==SDL_QUIT || (event->type==SDL_WINDOWEVENT &&
       event->window.event==SDL_WINDOWEVENT_CLOSE && game_window_id && event->window.windowID==game_window_id))
        SDL_AtomicSet(&window_close_requested,1);
    return 1;
}
static void release_unfocused(void){
    if(!SDL_AtomicSet(&release_required,0)) return;
    pause_edge=temporary_escape=0;
    fc_frontend_blur();
    fc_report_cancel();
    unsigned held=0,remaining=0;
    for(unsigned key=1;key<256;key++) {
        if(hle_input_vk(key)&0x80) { held++; hle_input_key_state(key,0); }
        if(hle_input_vk(key)&0x80) remaining++;
    }
    fprintf(stderr,"input focus lost, cleared controls held=%u remaining=%u visit=%u\n",
            held,remaining,visit.active?visit.id:0);
}
extern int (*fc_input_filter)(const SDL_Event *,int);
static inline int host_input(const SDL_Event *event,int vk){
    if(event->type==SDL_WINDOWEVENT){
        /* The watch also catches losses consumed by modal loops. In the
           main queue, finish each loss before accepting fresh input from
           a gain in the same poll. Re-latch a later loss in queue order. */
        if(event->window.windowID==game_window_id){
            if(event->window.event==SDL_WINDOWEVENT_FOCUS_LOST)SDL_AtomicSet(&release_required,1);
            if(event->window.event==SDL_WINDOWEVENT_FOCUS_GAINED)release_unfocused();
        }
        return 0;
    }
    if(event->type!=SDL_KEYDOWN && event->type!=SDL_KEYUP)return 0;
    int scancode=event->key.keysym.scancode,down=event->type==SDL_KEYDOWN;
    if(fc_watching())return 1;
    /* A shortcut owns its repeats and release even if Alt lifts first.
       A new press replaces a release lost to a panel or focus switch.
       A pad's virtual Return or Tab is a separate action. */
    if((scancode==SDL_SCANCODE_RETURN || scancode==SDL_SCANCODE_KP_ENTER ||
        scancode==SDL_SCANCODE_TAB) && !fc_pad_sent_key(&event->key)){
        static Uint8 modified[SDL_NUM_SCANCODES];
        int alt=event->key.keysym.mod&KMOD_ALT;
        if(down && event->key.repeat){
            /* Adding Alt during a plain hold cannot start a second action. */
            if(alt || modified[scancode])return 1;
        }else if(down){
            modified[scancode]=alt || (scancode==SDL_SCANCODE_TAB && (hle_input_vk(0x12)&0x80));
            if(modified[scancode] && scancode==SDL_SCANCODE_TAB)
                fprintf(stderr,"input reserved Alt+Tab\n");
        }
        if(modified[scancode]){
            if(!down)modified[scancode]=0;
            /* The presenter toggles on main Return down. Keypad Enter
               keeps both guest key events without activating setup. */
            return scancode==SDL_SCANCODE_TAB || (scancode==SDL_SCANCODE_RETURN && !down);
        }
    }
    if(vk && fc_pad_shared_release(&event->key,hle_input_vk(vk)&0x80))return 1;
    if(scancode==(int)fc_pad_report_key() && fc_report_key(down,!reader.file && visit.active && visit.live &&
       !visit.leaving && MEM32(0x511fb8)==4 && !SDL_AtomicGet(&release_required)))return 1;
    if(scancode==SDL_SCANCODE_ESCAPE && down && visit.active && visit.live &&
       MEM32(0x511fb8)==4 && !(hle_input_vk(0x1b)&0x80)) pause_edge=1;
    fc_keyboard_binding_state(scancode,down);
    if(!fc_frontend_key(scancode,down,event->key.keysym.mod))return 0;
    /* Setup owns navigation messages, but a held arrow is still down
       when the player starts a mission. Preserve only its instantaneous
       keyboard state. The normal bindings resolve it at the first sample.
       Focus loss and modal panels already clear this state. */
    switch(scancode){
    case SDL_SCANCODE_LEFT:  hle_input_key_state(0x25,down);break;
    case SDL_SCANCODE_UP:    hle_input_key_state(0x26,down);break;
    case SDL_SCANCODE_RIGHT: hle_input_key_state(0x27,down);break;
    case SDL_SCANCODE_DOWN:  hle_input_key_state(0x28,down);break;
    }
    return 1;
}
static void before_input_sample(void){
    release_unfocused();
    fc_keyboard_held_modifiers();
    if(pause_edge && visit.active && visit.live && MEM32(0x511fb8)==4 &&
       !(hle_input_vk(0x1b)&0x80)){
        hle_input_key_state(0x1b,1);
        temporary_escape=1;
        fprintf(stderr,"input quick pause id=%u sample=%u\n",visit.id,samples);
    }
    pause_edge=0;
}
static void after_input_sample(void){
    if(temporary_escape) hle_input_key_state(0x1b,0);
    temporary_escape=0;
}
#else
static void before_input_sample(void){}
static void after_input_sample(void){}
#endif
