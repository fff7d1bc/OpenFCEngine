#ifndef FC_NATIVE_GEOMETRY_H
#define FC_NATIVE_GEOMETRY_H
#include "native_vector.h"

/* Columns and points use three consecutive 16.16 words. Buffers can
   overlap, including the input and destination of a single operation. */
typedef enum { FC_FORWARD_UP, FC_FORWARD, FC_UP_HEADING, FC_SIDE_AXIS } FcBasis;
typedef enum { FC_SCALE_XY=2, FC_SCALE_XYZ=3 } FcScaleAxes;
typedef enum { FC_STEP_FULL, FC_STEP_COARSE } FcStepPrecision;

void fc_cross(const volatile uint32_t a[3],const volatile uint32_t b[3],
              volatile uint32_t out[3]);
/* Only FC_FORWARD_UP and FC_UP_HEADING read the hint. */
void fc_orientation(FcBasis kind,const volatile uint32_t axis[3],
                    const volatile uint32_t *hint,volatile uint32_t out[9],
                    const volatile uint16_t *roots);
void fc_transform_points(const volatile uint32_t matrix[9],const volatile uint32_t *points,
                         volatile uint32_t *out,uint32_t count);
void fc_transform_point(const volatile uint32_t matrix[9],const volatile uint32_t point[3],
                        volatile uint32_t out[3]);
void fc_transpose(const volatile uint32_t matrix[9],volatile uint32_t out[9]);
void fc_invert_pose(const volatile uint32_t pose[12],volatile uint32_t out[12]);

uint32_t fc_vector_length(const volatile uint32_t point[3]);
uint32_t fc_separation(const volatile uint32_t a[3],const volatile uint32_t b[3]);
uint32_t fc_ground_distance(const volatile uint32_t a[3],const volatile uint32_t b[3]);
/* Both functions return the length before rescaling the vector in place. */
uint32_t fc_guidance(volatile uint32_t point[3]);
uint32_t fc_planar(volatile uint32_t point[2]);
void fc_scale_point(volatile uint32_t *point,uint32_t factor,FcScaleAxes axes);
void fc_step(const volatile uint32_t base[3],const volatile uint32_t direction[3],
             uint32_t factor,volatile uint32_t out[3],FcStepPrecision precision);
void fc_listener_pose(const volatile uint32_t point[3],uint32_t heading,volatile uint32_t out[4]);
#endif
