#ifndef FC_NATIVE_MOVEMENT_H
#define FC_NATIVE_MOVEMENT_H
#include "math/native_vector.h"

/* PC player movement substeps. Values are signed words represented by
   their raw bits. Horizontal components are X and Z in world space. */
typedef struct {
    uint32_t x,z,amount,force_x,force_z;
} FcMotionRequest;

typedef struct {
    uint32_t x,y,z,support,drag;
} FcSupport;

FcMotionRequest fc_motion_request(uint32_t x,uint32_t z,uint32_t amount,
                                  uint32_t strafe,uint32_t diagonal);
uint32_t fc_surface_request(uint32_t requested,uint32_t response);
int fc_unsupported_action(uint32_t action);
uint32_t fc_slope_strength(uint32_t horizontal);
FcSupport fc_slope_support(uint32_t x,uint32_t y,uint32_t z,uint32_t response);
uint32_t fc_horizontal_drag(uint32_t velocity,uint32_t drag);
uint32_t fc_vertical_drag(uint32_t velocity);
uint32_t fc_velocity_loss(uint32_t velocity);
uint32_t fc_other_slot(uint32_t slot);

/* Contact pushes and velocity use signed component words. The walking
   and hover callers shift velocity right eight bits for position updates.
   Pending and velocity are byte offsets into player records. The requested
   force is a caller-owned vector. */
enum { FC_IMPULSE_Y_LIMIT=256 };
typedef struct {
    uint32_t (*read)(uint32_t);
    void (*write)(uint32_t,uint32_t);
} FcImpulseOps;

/* X is retained from the nonzero test. Airborne motion halves the
   pending vector in place before the current form and surface are read. */
void fc_impulse_airborne(const FcImpulseOps *io,uint32_t pending,uint32_t x);

/* A form or surface penalty halves only this axis's contribution.
   Commit each sum before requesting the next axis, including on overlap. */
typedef struct { uint32_t before,contribution,sum; } FcImpulseForce;
FcImpulseForce fc_impulse_force(const FcImpulseOps *io,uint32_t pending,
                                const volatile uint32_t *force,int reduced);

/* After projection, damp X and Y, capture Z and clear the pending push.
   The caller writes the remaining Z velocity after the push is cleared. */
typedef struct { uint32_t before,loss,remaining; } FcImpulseZ;
FcImpulseZ fc_impulse_damp(const FcImpulseOps *io,uint32_t pending,uint32_t velocity);
#endif
