#ifndef FC_DESKTOP_EVENTS_H
#define FC_DESKTOP_EVENTS_H

#include <stdint.h>

/* Bindings use the byte-sized virtual key identifiers from controls.txt.
   An edge from a physical keyboard can change the toggle bit. Releasing
   a held key on focus loss or restoring one after a modal panel cannot. */
uint8_t fc_key_bits(uint32_t key);
void fc_set_held_key(uint32_t key,int down);
void fc_keyboard_event(uint32_t key,int down);

/* The three left-button codes are also used by the replay menu driver. */
enum FcPointerAction {
    FC_POINTER_MOVE=0x200, FC_LEFT_PRESS, FC_LEFT_RELEASE,
    FC_RIGHT_PRESS=0x204, FC_RIGHT_RELEASE,
    FC_MIDDLE_PRESS=0x207, FC_MIDDLE_RELEASE
};
void fc_pointer_event(uint32_t action,int x,int y);
void fc_pointer_position(int *x,int *y);

/* One logical 640 by 480 menu, including when there is no visible window.
   The renderer maps physical input to this space before delivery. */
int fc_desktop_active(void);
void fc_post_close(void);

/* Standalone queue checks can supply a viewport and inspect pending events. */
void fc_desktop_begin(int width,int height);
enum FcDesktopEventKind {
    FC_DESKTOP_NONE, FC_DESKTOP_MOTION, FC_DESKTOP_BUTTON,
    FC_DESKTOP_REDRAW, FC_DESKTOP_CLOSE
};
typedef struct {
    enum FcDesktopEventKind kind;
    int x,y;
    unsigned button;
    int down;
} FcDesktopEvent;
FcDesktopEvent fc_desktop_next(void);

#endif
