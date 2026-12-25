#ifndef FC_IMPACT_DEPTH_H
#define FC_IMPACT_DEPTH_H
#include <stdint.h>

/* The packet sorter overwrites depth with a link. Keep only the information
   needed to compare a radial effect with a connected surface or with
   the fragments it emitted. Attachment values are opaque identities
   borrowed for this camera only. Never dereference them at draw time. */
enum { FC_IMPACT_PACKETS=8192, FC_IMPACT_FLASHES=64 };
struct fc_impact_face {
    uint16_t model;
    int16_t depth[4],bias;
    uint32_t attachment;  /* Loose fragment instead of an intact model. */
    uint8_t unit;         /* Opaque unit surface eligible for lighting. */
};
struct fc_impact_flash {
    uint32_t first;
    int key;
    unsigned wedges;
    uint32_t attachment;
    int front;            /* Camera-space depth at the front of the burst. */
};
struct fc_impact_pass {
    uint32_t base;
    unsigned count;
    struct fc_impact_flash flash[FC_IMPACT_FLASHES];
    struct fc_impact_face face[FC_IMPACT_PACKETS];
};
#endif
