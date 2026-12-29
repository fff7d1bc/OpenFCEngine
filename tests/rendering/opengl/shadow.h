#ifndef FC_PC_SHADOW_H
#define FC_PC_SHADOW_H
#include <stdint.h>

#include "rendering/vertex.h"
#include "local_lights.h"
#include "rendering/impact_depth.h"

/* Soft Glows uses terrain edges to fade seams. Dynamic Lights uses the
   same corners to test which triangles a source can illuminate. Both
   borrow this camera's terrain before the next camera reuses the arena. */
struct fc_terrain_corner {int x,y,z,depth;};
struct fc_terrain_polygon {unsigned count;struct fc_terrain_corner p[4];};
struct fc_terrain_pass {
    uint32_t base;
    unsigned count;
    const struct fc_terrain_polygon *faces;
};

/* Admitted flame sprites and optional split debris tips. No light slot is needed. */
enum { FC_FIRE_LIMIT=64 };
struct fc_fire_sprite {uint32_t packet,tip;int x,y,z,radius;};
struct fc_fire_pass {
    unsigned count;
    struct fc_fire_sprite sprites[FC_FIRE_LIMIT];
};

/* Immutable for one synchronous renderer submission. The renderer copies
   all used attributes and caster values before returning to the game. */
#define FC_SHADOW_MAX 96
#define FC_SHADOW_FAN 255
struct fc_shadow_pass {
    float transforms[FC_SHADOW_MAX][8]; /* center XYZ, strength, inverse basis */
    unsigned count;
    uint32_t base;
    const struct fc_shadow_vertex *packet[8192]; /* triangle list order */
};
/* Close the camera before decoding. A later camera may reuse all
   referenced geometry, so the caller consumes these views synchronously. */
enum fc_overlay_use { FC_OVERLAY_OMIT, FC_OVERLAY_MAP, FC_OVERLAY_SCENE };
struct fc_overlays {
    struct fc_terrain_pass terrain;
    struct fc_shadow_pass shadows;
    struct fc_light_pass lights;
    struct fc_fire_pass fire;
    const struct fc_occlusion_pass *occlusion;
    struct fc_impact_pass impacts;
    int has_impacts;
};
_Static_assert(sizeof(struct fc_light_pass)==484 && sizeof(struct fc_fire_pass)==1540 &&
               sizeof(struct fc_terrain_polygon)==68 && sizeof(struct fc_shadow_vertex)==20 &&
               sizeof(struct fc_impact_pass)==165128,"camera overlay layout");
void fc_prepare_overlays(int expanded,unsigned tick,enum fc_overlay_use mode,struct fc_overlays *out);
#endif
