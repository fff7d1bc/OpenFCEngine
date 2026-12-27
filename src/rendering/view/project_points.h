#ifndef FC_PROJECT_POINTS_H
#define FC_PROJECT_POINTS_H
#include "native_projection.h"

typedef struct { int16_t x,y,z; uint16_t flags; } FcProjectedPoint;
_Static_assert(sizeof(FcProjectedPoint)==8,"packed point stride");

/* Project packed eight-byte view coordinates in place. Each point also
   receives a one-byte clipping mask in the caller's separate array. */
void fc_project_points(void *points,uint8_t *masks,uint32_t count);

/* A rejected volume can be outside the window or behind the near plane.
   The glow pass rechecks only window rejections for the wider display. */
enum FcPointClip { FC_POINT_OUTSIDE, FC_POINT_NEAR, FC_POINT_INSIDE };
enum FcPointClip fc_clip_point(const void *point,uint32_t radius,enum FcFrustum kind);
void fc_project_quad(void *quad);

#endif
