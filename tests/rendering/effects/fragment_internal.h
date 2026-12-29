#ifndef FC_FRAGMENT_INTERNAL_H
#define FC_FRAGMENT_INTERNAL_H

#include "rendering/effects/native_effectsvc.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "platform/records.h"

/* A whole-model effect owns a state block. A loose-face effect uses
   the same field for a borrowed material table. */
enum { FC_FRAGMENT_MODEL=8, FC_FRAGMENT_BREAKUP=16, FC_FRAGMENT_ATTACHED=0x80 };
enum {
    FRAGMENT_DURATION=22, FRAGMENT_SUCCESSOR=100, FRAGMENT_CHILD=101,
    FRAGMENT_QUOTA=122, FRAGMENT_FLAGS=123, FRAGMENT_MAXIMUM=125,
    FRAGMENT_MODEL_STATE=128, FRAGMENT_MATERIALS=128, FRAGMENT_HEAD=132,
    FRAGMENT_LINK_POSITION=40, FRAGMENT_LINK_RADIUS=60
};
enum {
    PART_NORMAL=32, PART_KIND=40, PART_STYLE=41, PART_MATERIAL=42,
    PART_PITCH=44, PART_YAW=46, PART_PITCH_RATE=48, PART_YAW_RATE=50,
    PART_VELOCITY=52, PART_GRAVITY=64, PART_LIFETIME=68, PART_RADIUS=70,
    PART_POSITION=76, PART_LINK=PART_POSITION
};

static inline uint32_t fc_fragment_position(uint32_t part) {
    if (fc_get_u8(part+PART_KIND)&FC_FRAGMENT_ATTACHED)
        return fc_get_u32(part+PART_LINK)+FRAGMENT_LINK_POSITION;
    return part+PART_POSITION;
}

void fc_draw_fragments(uint32_t first,const void *eye);
#endif
