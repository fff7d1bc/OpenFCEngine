/* Offsets in four different PC actor records. Keep reads and writes at
   the call site. A class 27 deployment and a class 21 component share the
   motion vector and clip prefix but have unrelated fields after it. */
#ifndef FC_REWRITE_HINGE_FRAME_H
#define FC_REWRITE_HINGE_FRAME_H
#include "gameplay/ai/rewrite_capture_layout.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/physics/rewrite_motion_layout.h"

enum {
    PC_HINGE_BUNDLE=4, PC_HINGE_DEFINITION=8, /* pointers in construction request */
    PC_MODEL_ANIMATIONS=16,                 /* pointer in model resource */
    PC_ACTOR_VOLUME_RADIUS=PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS,
    PC_ACTOR_HEIGHT=PC_ACTOR_MODEL+PC_SHAPE_HEIGHT, PC_ACTOR_RADIUS=PC_ACTOR_MODEL+PC_SHAPE_RADIUS,
    PC_ACTOR_FRAME=PC_ACTOR_MODEL+PC_SHAPE_FRAME
};

/* Class 27. Signed displacement in the definition is ordered Z, X, Y.
   The saved path survives reuse of the direction vector for aiming. */
enum {
    PC_DEPLOY_DEF_WEAPON=36, PC_DEPLOY_DEF_FLAGS=52, PC_DEPLOY_DEF_LAYER=53,
    PC_DEPLOY_DEF_HEIGHT=54, PC_DEPLOY_DEF_YAW=56, PC_DEPLOY_DEF_Z=58,
    PC_DEPLOY_DEF_X=60, PC_DEPLOY_DEF_Y=62, PC_DEPLOY_DEF_SPEED=64,
    PC_DEPLOY_DEF_PERIOD=66, PC_DEPLOY_DEF_SECOND_PERIOD=68, PC_DEPLOY_DEF_CLIPS=70
};
enum {
    PC_DEPLOY_WEAPON=160, PC_DEPLOY_STATE=220, PC_DEPLOY_FLAGS=221,
    PC_DEPLOY_TIMER=222, PC_DEPLOY_SECOND_PERIOD=224, PC_DEPLOY_PERIOD=226,
    PC_DEPLOY_YAW=228, PC_DEPLOY_ANIM_RATE=230, PC_DEPLOY_RATE=232,
    PC_DEPLOY_PROGRESS=236, PC_DEPLOY_LENGTH=240,
    PC_DEPLOY_ANCHOR=244, PC_DEPLOY_PATH=256, /* two vectors of three i32 */
    PC_DEPLOY_CLIPS=268, PC_DEPLOY_CHANNEL=275
};

/* Class 14 and class 38. The attached trigger uses a template number
   until the first carrier lookup replaces it with a runtime identity. */
enum {
    PC_TRIGGER_DEF_RADIUS=36, PC_TRIGGER_DEF_LAYER=38, PC_TRIGGER_DEF_FLAGS=40,
    PC_TRIGGER_DEF_FILTER=41, PC_TRIGGER_DEF_VALUE=42, PC_TRIGGER_DEF_CARRIER=44,
    PC_TRIGGER_DEF_POINT=46, PC_TRIGGER_DEF_Z=48, PC_TRIGGER_DEF_X=50, PC_TRIGGER_DEF_Y=52
};
enum {
    PC_TRIGGER_MODEL_FLAGS=114, PC_TRIGGER_FLAGS=160, PC_TRIGGER_FILTER=161,
    PC_TRIGGER_VALUE=162, PC_TRIGGER_LAST_TIME=164, PC_TRIGGER_CARRIER=168,
    PC_TRIGGER_CARRIER_NUMBER=172,                 /* sign-extended while pending */
    PC_TRIGGER_CARRIER_ID=PC_TRIGGER_CARRIER_NUMBER, /* live ID after binding, -3 on loss */
    PC_TRIGGER_POINT=176, PC_TRIGGER_PENDING=177,
    PC_TRIGGER_HALF_X=178, PC_TRIGGER_HALF_Y=180, PC_TRIGGER_HALF_Z=182
};

/* Class 32 shares its mode, timer, recipient, clip and contact threshold
   with the pad contact handler in rewrite_capture_layout.h. */
enum {
    PC_GRANT_DEF_LAYER=36, PC_GRANT_DEF_FILTER=37, PC_GRANT_DEF_VALUE=38,
    PC_GRANT_DEF_HEIGHT=40, PC_GRANT_DEF_TRIGGER=42, PC_GRANT_DEF_PAYLOAD=44,
    PC_GRANT_DEF_YAW=48, PC_GRANT_DEF_DELAY=50, PC_GRANT_DEF_AMOUNT=52
};
enum {
    PC_GRANT_SCRIPT=PC_ACTOR_EVENT_SCRIPT,
    PC_GRANT_PAYLOAD=180, PC_GRANT_VALUE=186, PC_GRANT_FILTER=188,
    PC_GRANT_DELAY=190,              /* i16 seconds, negative disables */
    PC_GRANT_REMAINING=192,          /* i32 ticks, separate from the grant timer */
    PC_GRANT_AMOUNT=196, PC_GRANT_YAW=200,
    PC_GRANT_ITEM_MODEL=212, PC_GRANT_ITEM_CLIP=288,
    PC_GRANT_ITEM_BASIS=PC_GRANT_ITEM_MODEL+PC_SHAPE_BASIS,
    PC_GRANT_ITEM_POSITION=PC_GRANT_ITEM_MODEL+PC_SHAPE_ORIGIN,
    PC_GRANT_ITEM_LINK=24,           /* on the resource bundle */
    PC_PLAYER_GRANT_LATCH=160       /* i16 on the player's private record */
};

/* The part factory builds this class 21 definition on the stack. The
   socket initializer loads a model through a slot, then stores the
   normalized rate and heading on the new part. */
enum {
    PC_HINGE_DEF_POSITION=8,        /* three i32 socket coordinates */
    PC_HINGE_DEF_SPEED=36,          /* i32 */
    PC_HINGE_DEF_HEADING=40,        /* i16 */
    PC_HINGE_DEF_SOCKET=42, PC_HINGE_DEF_FLAGS=43, /* u8 */
    PC_HINGE_DEF_MODEL_SLOT=44, PC_HINGE_DEF_PARENT=48 /* pointers */
};

/* Class 21. Flags are accessed as a halfword or as either byte.
   The carrier's movement and basis are separate from its component's. */
enum {
    PC_HINGE_WEAPON=160, PC_HINGE_SELECTOR=166, PC_HINGE_TARGET=184,
    PC_HINGE_TARGET_ID=188, PC_HINGE_YAW=220, PC_HINGE_PITCH=222,
    PC_HINGE_RATE=224, PC_HINGE_HOME=228, PC_HINGE_SOCKET=230,
    PC_HINGE_LATCH=231, PC_HINGE_FLAGS=232, PC_HINGE_FLAGS_HIGH=233,
    PC_HINGE_PARENT=236,
    PC_PARENT_BASE_SPEED=268, PC_PARENT_FLAGS=280, PC_PARENT_YAW=298
};
#endif
