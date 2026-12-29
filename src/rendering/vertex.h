#ifndef FC_RENDER_VERTEX_H
#define FC_RENDER_VERTEX_H
#include <stdint.h>

/* Vertex attributes and blend IDs shared with the SDL pipeline descriptor. */
struct fc_shadow_vertex {
    float surface[4];  /* Terrain XYZ / depth and 1 / depth. Negative W tags a glow or flame fade. */
    uint8_t ids[4];    /* up to 4 intersecting footprints, one based */
};

typedef struct hd_vertex {
    float x,y,u,v,r,g,b,row;          /* camera pixels, UV, tint, palette row */
    struct fc_shadow_vertex shadow;
    uint8_t bounds[4];                 /* minimum U,V followed by maximum U,V */
    uint16_t lights;                   /* lamp mask and receiver */
} hd_vertex;

enum hd_blend { HD_OPAQUE, HD_OVER, HD_ADD, HD_SUBTRACT };

#endif
