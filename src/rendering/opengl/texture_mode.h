#ifndef FC_TEXTURE_MODE_H
#define FC_TEXTURE_MODE_H

#include <stdint.h>

/* Transient read-only view of the loader's private copies. A terrain
   page has 256 x 256 source pixels, matching coverage indices, and a
   256-entry neutral lighting row. A zero serial means an empty slot. */
enum { FC_TEXTURE_SHEETS=11, FC_PAGE_SIDE=256, FC_PAGE_PIXELS=FC_PAGE_SIDE*FC_PAGE_SIDE };
typedef struct fc_texture_page {
    uint64_t serial;
    const uint16_t *source;
    const uint8_t *indices,*neutral;
} fc_texture_page;

/* Stable upscaling.fcp values, independent of gameplay, recordings and
   the legacy appearance flags. Direct colour is a diagnostic control. */
enum fc_texture_mode {
    FC_TEXTURE_ORIGINAL=0,
    FC_TEXTURE_DIRECT=1,
    FC_TEXTURE_2X=2,
    FC_TEXTURE_4X=3,
    FC_TEXTURE_4X_SHARP=4,
    FC_TEXTURE_COUNT
};

/* Display and the paused scene use this same list. Choice indices are
 * deliberately separate from the IDs stored on disk. */
static const int fc_texture_choices[]={
    FC_TEXTURE_ORIGINAL,FC_TEXTURE_2X,FC_TEXTURE_4X,FC_TEXTURE_4X_SHARP
};
enum { FC_TEXTURE_CHOICES=sizeof fc_texture_choices/sizeof *fc_texture_choices };
static inline int fc_texture_choice_index(int mode){
    for(int i=0;i<FC_TEXTURE_CHOICES;i++)if(fc_texture_choices[i]==mode)return i;
    return -1;
}
static inline int fc_texture_user_mode(int mode) {
    return fc_texture_choice_index(mode)>=0;
}

static inline int fc_texture_step(int mode,int direction) {
    do {
        mode=(mode+FC_TEXTURE_COUNT+(direction<0?-1:1))%FC_TEXTURE_COUNT;
    } while(!fc_texture_user_mode(mode));
    return mode;
}

static inline unsigned fc_texture_scale(int mode) {
    switch (mode) {
        case FC_TEXTURE_DIRECT: return 1;
        case FC_TEXTURE_2X: return 2;
        case FC_TEXTURE_4X:
        case FC_TEXTURE_4X_SHARP: return 4;
        default: return 0;
    }
}

#endif
