#ifndef FC_NATIVE_GEOMETRY_H
#define FC_NATIVE_GEOMETRY_H
#include "native_vector.h"

/* Offsets are bytes. Keeping the input and output in the same address
   space permits both partial overlap and in-place operations. */
typedef struct {
    uint32_t (*read)(uint32_t);
    void (*write)(uint32_t,uint32_t);
} FcGeometry;
typedef struct { uint32_t positive, negative, reduced_y; } FcCrossTerms;
typedef struct {
    FcVector rows[3], input;
    FcDot last;
} FcTransform;
typedef enum { FC_FORWARD_UP, FC_FORWARD, FC_UP_HEADING, FC_SIDE_AXIS } FcBasis;
typedef struct {
    void (*cross)(FcBasis,uint32_t,uint32_t,uint32_t);
    void (*normalize)(FcBasis,uint32_t,FcVector);
} FcBasisOps;
typedef struct { uint32_t last, scaled; } FcScale;
typedef struct { uint32_t base, direction, offset; } FcStep;
typedef struct { uint32_t x,z,delta,half; } FcGroundDistance;
typedef struct {
    FcVector scaled;
    FcDot squares;
    uint32_t largest;
    int shift;
} FcDirection;
FcCrossTerms fc_cross(const FcGeometry *io,uint32_t a,uint32_t b,uint32_t out);
FcVector fc_orientation(const FcGeometry *io,const FcBasisOps *ops,FcBasis kind,
                        uint32_t axis,uint32_t hint,uint32_t out);
void fc_transform_points(const FcGeometry *io,uint32_t matrix,uint32_t points,
                         uint32_t out,uint32_t count,FcTransform *state);
void fc_transform_point(const FcGeometry *io,uint32_t matrix,uint32_t point,
                        uint32_t out,FcTransform *state);
FcVector fc_transpose(const FcGeometry *io,uint32_t matrix,uint32_t out);
FcVector fc_reverse_translation(const FcGeometry *io,uint32_t out);
FcApproximation fc_separation(const FcGeometry *io,uint32_t a,uint32_t b);
FcGroundDistance fc_ground_distance(const FcGeometry *io,uint32_t a,uint32_t b);
FcDirection fc_direction(const FcGeometry *io,uint32_t point);
uint32_t fc_unit_factor(uint32_t length);
FcScale fc_scale_point(const FcGeometry *io,uint32_t point,uint32_t factor,int planar);
FcStep fc_step(const FcGeometry *io,uint32_t base,uint32_t direction,
               uint32_t factor,uint32_t out,int coarse);
uint32_t fc_listener_pose(const FcGeometry *io,uint32_t point,uint32_t heading,uint32_t out);
#endif
