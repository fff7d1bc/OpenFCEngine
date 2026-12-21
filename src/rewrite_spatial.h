#ifndef FC_REWRITE_SPATIAL_H
#define FC_REWRITE_SPATIAL_H
#include <stdint.h>

void fc_guest_cross(void);
void fc_guest_forward_up(void);
void fc_guest_forward(void);
void fc_guest_up_heading(void);
void fc_guest_side_axis(void);
void fc_guest_transform_many(void);
void fc_guest_transform_one(void);
void fc_guest_transpose(void);
void fc_guest_invert_pose(void);
void fc_guest_length(void);
void fc_guest_separation(void);
void fc_guest_ground_separation(void);
void fc_guest_guidance(void);
void fc_guest_planar(void);
void fc_guest_scale_xyz(void);
void fc_guest_scale_xy(void);
void fc_guest_advance(void);
void fc_guest_advance_coarse(void);
void fc_guest_listener(void);
void fc_guest_listener_count(void);
#endif
