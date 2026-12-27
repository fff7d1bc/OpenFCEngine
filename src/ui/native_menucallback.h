#ifndef FC_NATIVE_MENUCALLBACK_H
#define FC_NATIVE_MENUCALLBACK_H
#include <stdint.h>
#include "rewrite_menu_layout.h"

/* The original checks the signed 16-bit intermediate after wrapping its
   storage width. Only the bound in the requested direction is enforced. */
static inline int mc_needs_wrap(uint32_t step,uint32_t count,int forward) {
    return forward ? (int16_t)step >= (int16_t)count : (int16_t)step < 0;
}
static inline uint32_t mc_wrap(uint32_t count,int forward) {
    return forward ? 0 : (uint16_t)(count-1u);
}
static inline uint32_t mc_media_top(unsigned compact) {
    return compact?60:64;
}
typedef struct {
    uint32_t graphic;
    int x,y;
} FcMenuLabel;

static inline FcMenuLabel fc_menu_label(FcMenuCaption caption,int crime) {
    switch (caption) {
    case FC_MENU_CAPTION_LEFT: return (FcMenuLabel){crime?148u:149u,6,346};
    case FC_MENU_CAPTION_RIGHT: return (FcMenuLabel){crime?147u:148u,332,346};
    default: return (FcMenuLabel){0};
    }
}

static inline uint32_t mc_shelf(unsigned slot,unsigned crime,uint32_t progress) {
    return (crime ? 0x487620u+15u*progress : 0x487610u)+5u*slot;
}
static inline uint32_t mc_map_column(unsigned crime,uint32_t index) {
    return (crime?0x4882e0u:0x488250u)+24u*index;
}
#endif
