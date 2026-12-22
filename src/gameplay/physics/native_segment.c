/* Integer geometry and actor search. The PC cell test
 * works in Z,X,Y order and returns world points in X,Y,Z order. */
#include "native_segment.h"
#include "math/native_integer.h"
#include "math/native_vector.h"

uint32_t fc_ray_midpoint(uint32_t first,uint32_t last) {
    return (uint32_t)((int32_t)(first+last)/2);
}

uint32_t fc_ray_divide(uint32_t numerator,uint32_t divisor) {
    return divisor?(uint32_t)((int64_t)(int32_t)numerator/(int32_t)divisor):0;
}

FcZxy fc_plane_basis(uint32_t a,uint32_t b,uint32_t c,uint32_t u,uint32_t v,uint32_t t) {
    return (FcZxy){v*(c-a)-32*(b-a),t*(b-a)-u*(c-a),u*32-t*v};
}

static uint32_t plane_side(FcZxy p,FcZxy n,uint32_t z,uint32_t height) {
    return (p.y-height*256)*n.y+(p.z-z)*n.z+p.x*n.x;
}

int fc_across_plane(FcZxy first,FcZxy last,FcZxy basis,uint32_t z,uint32_t height) {
    /* Equal signed side values count as a hit, even off the plane. */
    return (int32_t)(plane_side(first,basis,z,height)^plane_side(last,basis,z,height))<=0;
}

static uint32_t wall_edge(uint32_t from,uint32_t to,uint32_t coordinate) {
    return (from<<8)+fc_shift_signed((to-from)*coordinate,5);
}

FcWallSpan fc_wall_limits(uint32_t a,uint32_t b,uint32_t c,uint32_t d,uint32_t coordinate) {
    uint32_t first=wall_edge(a,d,coordinate),second=wall_edge(b,c,coordinate);
    return (int32_t)first<=(int32_t)second?(FcWallSpan){first,second}:(FcWallSpan){second,first};
}

FcRayRange fc_ray_distance(uint32_t dz,uint32_t dx) {
    uint32_t major=dz>>31?0u-dz:dz,minor=dx>>31?0u-dx:dx;
    if ((int32_t)minor>(int32_t)major) {
        uint32_t swap=minor;
        minor=major;
        major=swap;
    }
    int rotate=(int32_t)minor>(int32_t)fc_shift_signed(major,1);
    if (rotate) {
        uint32_t sum=75*major+106*minor;
        minor=major-minor;
        major=fc_shift_signed(sum,7);
    }
    return (FcRayRange){major+fc_shift_signed(minor,2)-fc_shift_signed(minor,6),rotate};
}

FcRayAxes fc_ray_axes(uint32_t first_z,uint32_t first_x,uint32_t last_z,uint32_t last_x) {
    uint32_t dz=last_z-first_z,dx=last_x-first_x;
    FcRayAxes axes={first_z,first_x,last_z,last_x,dz,dx,0};
    if ((int32_t)fc_magnitude32(dz)<(int32_t)fc_magnitude32(dx))
        axes=(FcRayAxes){first_x,first_z,last_x,last_z,dx,dz,1};
    if (axes.major>>31) {
        axes.first_major=0u-axes.first_major;
        axes.first_minor=0u-axes.first_minor;
        axes.end_major=0u-axes.end_major;
        axes.end_minor=0u-axes.end_minor;
        axes.major=0u-axes.major;
        axes.minor=0u-axes.minor;
        axes.flags|=2;
    }
    return axes;
}

/* The reciprocal is quantized first. The product is truncated before
 * restoring the sign. Intersections do a second signed shift. */
uint32_t fc_ray_slope(uint32_t delta,uint32_t positive_axis) {
    if ((int32_t)positive_axis<128) return delta<<10;
    uint32_t factor=0x80000000u/(positive_axis>>6);
    uint32_t magnitude=fc_fixed_product(factor,fc_magnitude32(delta));
    return delta>>31?0u-magnitude:magnitude;
}

uint32_t fc_ray_fraction(uint32_t distance,uint32_t span) {
    uint32_t divisor=fc_magnitude32(span)>>1;
    return divisor?fc_fixed_product(0x80000000u/divisor,fc_magnitude32(distance)):0;
}

uint32_t fc_ray_offset(uint32_t step,uint32_t distance) {
    return fc_shift_signed(fc_fixed_product(step,distance),5);
}

enum FcSearchAccess fc_search_access(uint32_t flags) {
    if (flags&1) return FC_SEARCH_BLOCKED;
    return flags&0x20000?FC_SEARCH_NONPLAYER_ONLY:FC_SEARCH_OPEN;
}

int fc_actor_mask(uint32_t field,uint32_t mask) {
    return (mask>>(field&31))&1;
}

enum FcSearchAction fc_search_match(uint32_t mode) {
    switch (mode) {
    case FC_SEARCH_FIRST: return FC_SEARCH_TAKE;
    case FC_SEARCH_RANDOM: return FC_SEARCH_COUNT;
    case FC_SEARCH_RANGE:
    case FC_SEARCH_VISIBLE: return FC_SEARCH_SCORE;
    default: return FC_SEARCH_ABORT;
    }
}

FcSearchDraw fc_search_draw(uint32_t draw,uint32_t population,int32_t list_length) {
    return (FcSearchDraw){draw%population,list_length>0};
}
