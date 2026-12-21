#ifndef FC_NATIVE_CAMERA_H
#define FC_NATIVE_CAMERA_H
#include <stdint.h>

/* The input latch is shared by the viewpoint and other player actions. */
typedef struct { uint32_t state; int write; } FcActionSample;
FcActionSample fc_action_sample(int down,uint32_t previous);

typedef enum { FC_ANGLE_CHANGED,FC_ANGLE_EQUAL,FC_ANGLE_STEP_UP,FC_ANGLE_STEP_DOWN } FcAngleEnd;
typedef struct {
    uint32_t value,start,target,remainder,correction;
    FcAngleEnd end;
} FcAngle;
FcAngle fc_camera_angle(uint32_t from,uint32_t to,uint32_t steps);

typedef struct { uint32_t curve,complement,offset,height; } FcPitch;
FcPitch fc_camera_pitch(uint32_t pitch);

typedef struct { uint32_t scale,square,drive; } FcHeightDrive;
FcHeightDrive fc_height_drive(uint32_t error);
uint32_t fc_height_offset(uint32_t error,uint32_t accumulated,uint32_t delta);

#endif
