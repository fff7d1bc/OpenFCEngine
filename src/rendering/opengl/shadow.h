#ifndef FC_PC_SHADOW_H
#define FC_PC_SHADOW_H
#include <stdint.h>

/* Track the source section and projected points for each terrain face. */
void fc_shadow_begin(uint32_t z,uint32_t x,uint32_t table);
void fc_shadow_section(uint32_t samples,uint32_t points,uint32_t origin);
void fc_shadow_face(uint32_t packet,uint32_t a,uint32_t b,uint32_t c,uint32_t d);
void fc_shadow_cast(uint32_t model,const uint32_t world[5][3],
                    uint32_t floor,uint32_t support,uint32_t intensity);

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
const struct fc_terrain_pass *fc_terrain_prepare(int expanded);

/* Admitted flame sprites and optional split debris tips. No light slot is needed. */
enum { FC_FIRE_LIMIT=64 };
struct fc_fire_sprite {uint32_t packet,tip;int x,y,z,radius;};
struct fc_fire_pass {
    unsigned count;
    struct fc_fire_sprite sprites[FC_FIRE_LIMIT];
};
const struct fc_fire_pass *fc_fire_prepare(int expanded);

/* Immutable for one synchronous renderer submission. The renderer copies
   all used attributes and caster values before returning to the game. */
#define FC_SHADOW_MAX 96
#define FC_SHADOW_FAN 255
struct fc_shadow_vertex {
    float surface[4];  /* Terrain XYZ / depth and 1 / depth. Negative W tags a glow or flame fade. */
    uint8_t ids[4];    /* up to 4 intersecting footprints, one based */
};
struct fc_shadow_pass {
    float transforms[FC_SHADOW_MAX][8]; /* center XYZ, strength, inverse basis */
    unsigned count;
    uint32_t base;
    const struct fc_shadow_vertex *packet[8192]; /* triangle list order */
};
const struct fc_shadow_pass *fc_shadow_prepare(int expanded,unsigned tick);
#endif
