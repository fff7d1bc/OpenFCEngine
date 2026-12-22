#ifndef FC_NATIVE_NAVIGATION_H
#define FC_NATIVE_NAVIGATION_H
#include <stdint.h>

/* Distances and headings keep the low bits after each PC fixed-point
 * operation. Reordering the divisions changes the length of a turn. */
typedef struct { uint32_t reciprocal,ratio; } FcRouteRatio;
FcRouteRatio fc_route_fraction(uint32_t distance,uint32_t length);
uint32_t fc_route_gap(uint32_t extent,uint32_t distance);
uint32_t fc_route_heading(uint32_t angle,uint32_t scale,uint32_t position);
uint32_t fc_route_weight(uint32_t gap,uint32_t scale);
uint32_t fc_route_ascent(uint32_t length,uint32_t progress);
typedef struct { uint32_t node[4]; } FcRouteExits;
FcRouteExits fc_route_exits(uint32_t packed,uint32_t tail);
/* These are branch indices for the PC junction table. Keep the two node
 * entries distinct even though both project toward the selected node. */
enum FcRoutePolicy {
    FC_ROUTE_RANDOM_SCORE=0, FC_ROUTE_TOWARD_ACTOR=1, FC_ROUTE_TOWARD_NODE=2,
    FC_ROUTE_AWAY_FROM_ACTOR=3, FC_ROUTE_TOWARD_NODE_14=4, FC_ROUTE_SKIP_SCORE=5
};
unsigned fc_route_policy(unsigned mode);
uint32_t fc_route_projection(uint32_t x,uint32_t z,uint32_t dx,uint32_t dz,uint32_t mode);
uint32_t fc_route_load(uint32_t score,uint32_t traffic);
typedef struct { uint32_t first,angle,length,scratch; } FcRouteFlat;
FcRouteFlat fc_route_flat(uint32_t x,uint32_t z,uint32_t scratch);
uint32_t fc_route_speed(uint32_t speed);
uint32_t fc_route_turn(int32_t current,int32_t progress,int32_t next);
/* Banking needs the unwrapped difference. The speed limit takes a
   12-bit gap, while steering takes the signed shortest turn. */
typedef struct { int32_t difference; uint32_t gap; int16_t change; } FcRouteYaw;
FcRouteYaw fc_route_yaw(int16_t from,int16_t to);
uint32_t fc_route_bank(int32_t difference);
#endif
