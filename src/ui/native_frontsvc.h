#ifndef FC_NATIVE_FRONTSVC_H
#define FC_NATIVE_FRONTSVC_H
#include <stdint.h>

enum { FC_ROW_DIRTY=1, FC_ROW_HIDDEN=4 };
enum FcButtonFace { FC_FACE_NORMAL, FC_FACE_HELD, FC_FACE_HOVER };
enum FcButtonFace fc_button_face(unsigned flags);
int fc_row_visible(uint32_t state);
int fc_row_redraw(uint32_t state);

int fc_menu_unlocked(int campaign,int progress,int limit);

int fc_button_tracks_hover(unsigned type);
uint16_t fc_menu_cycle(int16_t next,int16_t count);

enum { FC_MENU_GROUPS=3, FC_MENU_CHOICES=5, FC_MENU_IDS=6 };
extern const uint32_t fc_menu_item_id[FC_MENU_GROUPS][FC_MENU_CHOICES];
extern const int32_t fc_menu_item_row[FC_MENU_GROUPS][FC_MENU_IDS];


/* Held and hover are independent PC flag bits. Momentary buttons report a
   release, radio buttons report a press and selectors cycle once per press. */
enum {
    FC_BUTTON_DOWN=1, FC_BUTTON_HOVER=2, FC_BUTTON_DISABLED=4, FC_BUTTON_HIDDEN=8
};
typedef struct {
    uint32_t flags;
    uint16_t choice;
    int activate;
} FcMenuButtonState;

FcMenuButtonState fc_menu_button_step(uint32_t type,uint32_t flags,uint16_t choice,
                                      int16_t count,int inside,int down);

#endif
