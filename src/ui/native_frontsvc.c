#include "native_frontsvc.h"

/* A held button takes priority over hover. A missing variant can
   fall back to normal, even if both state bits were set. */
enum FcButtonFace fc_button_face(unsigned flags) {
    if (flags&1) return FC_FACE_HELD;
    return (flags&2)?FC_FACE_HOVER:FC_FACE_NORMAL;
}

int fc_row_visible(uint32_t state) {
    return !(state&FC_ROW_HIDDEN);
}

int fc_row_redraw(uint32_t state) {
    return (state&(FC_ROW_DIRTY|FC_ROW_HIDDEN))==FC_ROW_DIRTY;
}

/* Campaign uses the next map bound. In PA the selector checks
   completion of the last Sky Captain level on this map. */
int fc_menu_unlocked(int campaign,int progress,int limit) {
    return campaign?progress<limit:progress>9;
}

int fc_button_tracks_hover(unsigned type) {
    return type<=3;
}

/* The index wraps as a signed 16-bit value before checking the
   upper bound. An overflow can select the last item. */
uint16_t fc_menu_cycle(int16_t next,int16_t count) {
    if (next<0) return (uint16_t)(count-1);
    return next<count?(uint16_t)next:0;
}

/* Each of the three slots has five menu choices. The numeric IDs
   have a gap, and the menu order differs between slots. */
const uint32_t fc_menu_item_id[FC_MENU_GROUPS][FC_MENU_CHOICES]={
    {0,2,1,3,5},
    {16,18,19,20,21},
    {32,34,33,35,36}
};
const int32_t fc_menu_item_row[FC_MENU_GROUPS][FC_MENU_IDS]={
    {0,2,1,3,-1,4},
    {0,-1,1,2,3,4},
    {0,2,1,3,4,-1}
};
