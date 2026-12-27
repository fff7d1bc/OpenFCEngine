#ifndef FC_NATIVE_SEGMENT_H
#define FC_NATIVE_SEGMENT_H
#include <stdint.h>

typedef struct { uint32_t z,x,y; } FcZxy;
typedef struct { uint32_t low,high; } FcWallSpan;
typedef struct { uint32_t metric; int rotated; } FcRayRange;

/* Each player footprint starts with the last admitted wall preferred.
   A diagonal supplies a new signed distance limit even if the ray
   subsequently misses that diagonal. Keep it across cells and rays. */
typedef struct { int32_t limit; } FcWallSelection;
static inline FcWallSelection fc_begin_footprint(void) {
    return (FcWallSelection){0};
}
static inline void fc_wall_diagonal(FcWallSelection *walls,uint32_t end_side) {
    walls->limit=(int32_t)end_side;
}
static inline int fc_wall_nearer(FcWallSelection *walls,uint32_t metric) {
    if ((int32_t)metric>=walls->limit) return 0;
    walls->limit=(int32_t)metric;
    return 1;
}
uint32_t fc_ray_midpoint(uint32_t first,uint32_t last);
uint32_t fc_ray_divide(uint32_t numerator,uint32_t divisor);
FcZxy fc_plane_basis(uint32_t a,uint32_t b,uint32_t c,uint32_t u,uint32_t v,uint32_t t);
int fc_across_plane(FcZxy first,FcZxy last,FcZxy basis,uint32_t z,uint32_t height);
FcWallSpan fc_wall_limits(uint32_t a,uint32_t b,uint32_t c,uint32_t d,uint32_t coordinate);
FcRayRange fc_ray_distance(uint32_t dz,uint32_t dx);
typedef struct {
    uint32_t first_major,first_minor,end_major,end_minor,major,minor,flags;
} FcRayAxes;
FcRayAxes fc_ray_axes(uint32_t first_z,uint32_t first_x,uint32_t last_z,uint32_t last_x);
uint32_t fc_ray_slope(uint32_t delta,uint32_t positive_axis);
uint32_t fc_ray_fraction(uint32_t distance,uint32_t span);
uint32_t fc_ray_offset(uint32_t step,uint32_t distance);

/* The first pass checks flags before reading the source class. Random
   selection skips both checks when it walks the list a second time. */
enum FcSearchAccess { FC_SEARCH_BLOCKED, FC_SEARCH_NONPLAYER_ONLY, FC_SEARCH_OPEN };
enum FcSearchAccess fc_search_access(uint32_t flags);
int fc_actor_mask(uint32_t field,uint32_t mask);

enum FcSearchMode {
    FC_SEARCH_FIRST=0, FC_SEARCH_RANGE=1, FC_SEARCH_RANDOM=2,
    FC_SEARCH_VISIBLE=3, FC_SEARCH_SELF=6
};
/* Self returns before scanning. These actions apply only after a match. */
enum FcSearchAction { FC_SEARCH_ABORT, FC_SEARCH_TAKE, FC_SEARCH_COUNT, FC_SEARCH_SCORE };
enum FcSearchAction fc_search_match(uint32_t mode);

/* A positive first-pass count is required for the draw. Only the walk
   uses the new list length sampled after the draw. */
typedef struct { uint32_t ordinal; int rescan; } FcSearchDraw;
FcSearchDraw fc_search_draw(uint32_t draw,uint32_t population,int32_t list_length);

/* Equal priority earns a range check. A tie in distance, or a more
   distant candidate, needs strictly higher priority to replace the best. */
enum FcSearchRankTest { FC_SEARCH_BEFORE_RANGE, FC_SEARCH_NOT_CLOSER };
static inline uint32_t fc_search_rank(uint8_t damage_kind) {
    return damage_kind&15;
}
static inline int fc_search_rank_passes(enum FcSearchRankTest test,int32_t rank,int32_t best) {
    return test==FC_SEARCH_BEFORE_RANGE?rank>=best:rank>best;
}
#endif
