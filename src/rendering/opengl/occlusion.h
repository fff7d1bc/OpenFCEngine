#ifndef FC_PC_OCCLUSION_H
#define FC_PC_OCCLUSION_H
#include <stdint.h>

/* Per-corner view depths from this submission only. A packet's own
   sort key is a single value and becomes a link before the HD draw. */
enum { FC_OCCLUSION_FACES=256, FC_OCCLUSION_PACKETS=8192 };
enum occlusion_role { OCC_OTHER, OCC_WALL, OCC_LEDGE, OCC_DECK, OCC_SIGN, OCC_HUD };
struct fc_occlusion_tag {
    int16_t depth[4];
    int32_t height; /* world Y of the model base or the highest terrain corner */
    uint8_t role;
};
struct fc_occlusion_face {
    uint32_t packet;
    struct fc_occlusion_tag tag;
};
struct fc_occlusion_list {
    unsigned count;
    struct fc_occlusion_face face[FC_OCCLUSION_FACES];
};
struct fc_occlusion_pass {
    uint32_t base;
    /* Index relative to the first terrain packet. All untagged draws
       retain their original ordering against overlapping objects. */
    struct fc_occlusion_tag tags[FC_OCCLUSION_PACKETS];
};
const struct fc_occlusion_list *fc_wide_occluders(int expanded);
const struct fc_occlusion_pass *fc_occlusion_prepare(int expanded);
#endif
