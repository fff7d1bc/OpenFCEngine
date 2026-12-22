#ifndef FC_KEYBOARD_STATE_H
#define FC_KEYBOARD_STATE_H

#include <SDL3/SDL.h>
#include "win32hle.h"

/* Preserve the side-specific virtual keys used by controls.txt. The
   presenter still sends ordinary generic Shift and Ctrl key messages.
   The same key array is cleared on focus loss and entry to a panel. */
static inline void fc_keyboard_binding_state(int scancode,int down,SDL_Keymod modifiers){
    unsigned vk;
    switch(scancode){
    case SDL_SCANCODE_LSHIFT: vk=0xa0;break;
    case SDL_SCANCODE_RSHIFT: vk=0xa1;break;
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL:
        /* The presenter reserves Ctrl+GUI to release the mouse. */
        if(down && (modifiers&SDL_KMOD_GUI))return;
        vk=scancode==SDL_SCANCODE_LCTRL?0xa2:0xa3;
        break;
    case SDL_SCANCODE_APPLICATION:
    case SDL_SCANCODE_MENU: vk=0x5d;break;
    case SDL_SCANCODE_HELP: vk=0x2f;break;
    default:return;
    }
    hle_input_key_state(vk,down);
}

/* A release of either side clears the generic key in the presenter.
   Restore it at the next gameplay sample while the other side is held.
   Leave a directly supplied generic key alone when neither side is down. */
static inline void fc_keyboard_held_modifiers(void){
    if((hle_input_vk(0xa0)|hle_input_vk(0xa1))&0x80)hle_input_key_state(0x10,1);
    if((hle_input_vk(0xa2)|hle_input_vk(0xa3))&0x80)hle_input_key_state(0x11,1);
}
#endif
