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

#endif
