/* The session selects events for this window. Apply its focus and keyboard
   filters before handling shortcuts or publishing a change to the game. */
#include "screen_internal.h"
#include "game_window.h"
#include "player_exit.h"
#include "input/desktop_events.h"

/* PC controls.txt stores one byte per key. Both halves of a modifier pair
   share the same held bit. Physical number keys and keypad keys differ. */
static unsigned binding(SDL_Scancode code) {
    static const Uint8 key[SDL_SCANCODE_COUNT]={
        [SDL_SCANCODE_BACKSPACE]=8, [SDL_SCANCODE_TAB]=9,
        [SDL_SCANCODE_RETURN]=13, [SDL_SCANCODE_KP_ENTER]=13,
        [SDL_SCANCODE_LSHIFT]=16, [SDL_SCANCODE_RSHIFT]=16,
        [SDL_SCANCODE_LCTRL]=17, [SDL_SCANCODE_RCTRL]=17,
        [SDL_SCANCODE_LALT]=18, [SDL_SCANCODE_RALT]=18,
        [SDL_SCANCODE_PAUSE]=19, [SDL_SCANCODE_CAPSLOCK]=20,
        [SDL_SCANCODE_ESCAPE]=27, [SDL_SCANCODE_SPACE]=32,
        [SDL_SCANCODE_PAGEUP]=33, [SDL_SCANCODE_PAGEDOWN]=34,
        [SDL_SCANCODE_END]=35, [SDL_SCANCODE_HOME]=36,
        [SDL_SCANCODE_LEFT]=37, [SDL_SCANCODE_UP]=38,
        [SDL_SCANCODE_RIGHT]=39, [SDL_SCANCODE_DOWN]=40,
        [SDL_SCANCODE_INSERT]=45, [SDL_SCANCODE_DELETE]=46,
        [SDL_SCANCODE_0]='0', [SDL_SCANCODE_KP_0]=96,
        [SDL_SCANCODE_KP_MULTIPLY]=106, [SDL_SCANCODE_KP_PLUS]=107,
        [SDL_SCANCODE_KP_MINUS]=109, [SDL_SCANCODE_KP_PERIOD]=110,
        [SDL_SCANCODE_KP_DIVIDE]=111,
        [SDL_SCANCODE_SEMICOLON]=186, [SDL_SCANCODE_EQUALS]=187,
        [SDL_SCANCODE_COMMA]=188, [SDL_SCANCODE_MINUS]=189,
        [SDL_SCANCODE_PERIOD]=190, [SDL_SCANCODE_SLASH]=191,
        [SDL_SCANCODE_GRAVE]=192, [SDL_SCANCODE_LEFTBRACKET]=219,
        [SDL_SCANCODE_BACKSLASH]=220, [SDL_SCANCODE_RIGHTBRACKET]=221,
        [SDL_SCANCODE_APOSTROPHE]=222
    };
    if (code>=SDL_SCANCODE_1 && code<=SDL_SCANCODE_9) return '1'+code-SDL_SCANCODE_1;
    if (code>=SDL_SCANCODE_A && code<=SDL_SCANCODE_Z) return 'A'+code-SDL_SCANCODE_A;
    if (code>=SDL_SCANCODE_KP_1 && code<=SDL_SCANCODE_KP_9) return 97+code-SDL_SCANCODE_KP_1;
    if (code>=SDL_SCANCODE_F1 && code<=SDL_SCANCODE_F12) return 112+code-SDL_SCANCODE_F1;
    return (unsigned)code<SDL_SCANCODE_COUNT?key[code]:0;
}

static int reserved_modifier(SDL_Scancode code,SDL_Keymod mod) {
    if (!(mod&SDL_KMOD_CTRL) || !(mod&SDL_KMOD_GUI)) return 0;
    return code==SDL_SCANCODE_LCTRL || code==SDL_SCANCODE_RCTRL ||
           code==SDL_SCANCODE_LGUI || code==SDL_SCANCODE_RGUI;
}

static void keyboard(const SDL_Event *event) {
    const SDL_KeyboardEvent *key=&event->key;
    unsigned id=binding(key->scancode);
    if (fc_screen_player.input_filter && fc_screen_player.input_filter(event,(int)id)) return;
    int down=event->type==SDL_EVENT_KEY_DOWN;
    if (down && reserved_modifier(key->scancode,key->mod)) return;
    int shortcut=key->scancode==SDL_SCANCODE_RETURN && (key->mod&SDL_KMOD_ALT) &&
                 (down || !fc_screen_player.input_filter);
    if (shortcut || key->scancode==SDL_SCANCODE_F11) {
        if (down && !key->repeat) fc_screen_toggle();
    } else if (key->scancode==SDL_SCANCODE_F12) {
        if (down && !key->repeat) fc_screen_next_scale();
    } else if (id) fc_keyboard_event(id,down);
}

static void click(const SDL_Event *event) {
    Uint8 button=event->button.button;
    int left=button==SDL_BUTTON_LEFT;
    if (left && fc_screen_player.input_filter && fc_screen_player.input_filter(event,0)) return;

    int x,y,down=event->type==SDL_EVENT_MOUSE_BUTTON_DOWN;
    fc_screen_pointer(event->button.x,event->button.y,&x,&y);
    int action=left?(down?1:2):3;
    if (fc_screen_player.mouse && fc_screen_player.mouse(&x,&y,action)) return;
    switch (button) {
    case SDL_BUTTON_RIGHT: fc_pointer_event(down?FC_RIGHT_PRESS:FC_RIGHT_RELEASE,x,y);break;
    case SDL_BUTTON_MIDDLE: fc_pointer_event(down?FC_MIDDLE_PRESS:FC_MIDDLE_RELEASE,x,y);break;
    default: fc_pointer_event(down?FC_LEFT_PRESS:FC_LEFT_RELEASE,x,y);break;
    }
}

void fc_screen_event(SDL_Event event) {
    if (fc_is_window_event(event.type) && fc_screen_player.input_filter &&
        fc_screen_player.input_filter(&event,0)) return;

    switch (event.type) {
    case SDL_EVENT_QUIT:
        if (fc_desktop_active()) fc_post_close();
        else fc_exit_player(0);
        break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        keyboard(&event);
        break;
    case SDL_EVENT_MOUSE_MOTION: {
        int x,y;
        fc_screen_pointer(event.motion.x,event.motion.y,&x,&y);
        if (fc_screen_player.mouse) fc_screen_player.mouse(&x,&y,0);
        fc_pointer_event(FC_POINTER_MOVE,x,y);
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        click(&event);
        break;
    case SDL_EVENT_MOUSE_WHEEL: {
        int steps=event.wheel.integer_y;
        if (event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED) steps=(int)(0u-(unsigned)steps);
        if (steps && fc_screen_player.wheel) fc_screen_player.wheel(steps);
        break;
    }
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_EXPOSED:
        fc_screen_invalidate();
        break;
    }
}
