/* PC animated vehicle. The construction request points to an asset
   bundle and a separate definition containing both control blocks. */
#ifndef FC_REWRITE_ANIMATED_LAYOUT_H
#define FC_REWRITE_ANIMATED_LAYOUT_H
#include "rendering/models/rewrite_anim_layout.h"
#include "gameplay/combat/rewrite_cadence_layout.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/ai/rewrite_route_layout.h"

enum {
    PC_ANIMATED_BUNDLE=4, PC_ANIMATED_DEFINITION=8,
    PC_ANIMATED_BUNDLE_GRAPH=24, PC_ANIMATED_MODEL_CLIPS=16,
    PC_ANIMATED_DEF_CADENCE=36, PC_ANIMATED_DEF_ROUTE=52,
    PC_ANIMATED_DEF_CLIP=72, PC_ANIMATED_DEF_COLOR=73, PC_ANIMATED_DEF_TERMINAL=74
};
enum {
    PC_ANIMATED_MODEL_FRAME=PC_ACTOR_MODEL+PC_SHAPE_FRAME, /* i16 bounds index */
    PC_ANIMATED_CADENCE=160,
    PC_ANIMATED_CLOCK=PC_ANIMATED_CADENCE+PC_CADENCE_BYTES,
    PC_ANIMATED_ROUTE=220,
    PC_ANIMATED_ROUTE_FLAGS=PC_ANIMATED_ROUTE+PC_ROUTE_FLAGS
};

/* Falling disables firing. The fall update in routecontact uses this
   part of the cadence block for its own pitch, roll and descent. */
enum {
    PC_FALL_RATE=170,        /* i16 */
    PC_FALL_SPEED=172, PC_FALL_PITCH=176, /* i32 */
    PC_FALL_ROLL=180         /* i16 */
};

/* Class 5 has three separate bytes here. On carriers and squads these
   positions overlap the first PC_ACTOR_PARTS pointer. */
enum {
    PC_TERMINAL_CLIP=344, PC_ANIMATED_COLOR=345, PC_TERMINAL_STATE=346,
    PC_ANIMATED_BYTES=348
};
#endif
