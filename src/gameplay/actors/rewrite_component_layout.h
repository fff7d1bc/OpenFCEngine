/* PC component actors. Offsets are bytes. The explicit target is owned
   by the embedded firing controller. A scan has its own pointer and ID. */
#ifndef FC_REWRITE_COMPONENT_LAYOUT_H
#define FC_REWRITE_COMPONENT_LAYOUT_H
#include "rendering/models/rewrite_anim_layout.h"
#include "gameplay/combat/rewrite_cadence_layout.h"
#include "gameplay/physics/rewrite_contact_layout.h"

enum {
    PC_COMPONENT_DEF_CLASS=4, PC_COMPONENT_DEF_CADENCE=36,
    PC_COMPONENT_DEF_LAYER=52, PC_COMPONENT_DEF_FIELD=53, /* i8, u8 */
    PC_COMPONENT_DEF_VALUE=54, PC_COMPONENT_DEF_YAW=56,   /* i16 */
    PC_COMPONENT_DEF_HEIGHT=58, PC_COMPONENT_DEF_RATE=60,
    PC_COMPONENT_DEF_RANGE=62, PC_COMPONENT_DEF_FLAGS=64, /* i16, u8 */
    PC_COMPONENT_DEF_LINK_FLAGS=68, PC_COMPONENT_DEF_LINK_YAW=70 /* u8, i16 */
};
enum {
    PC_COMPONENT_MODEL_ANIM=16,              /* pointer in the model resource */
    PC_COMPONENT_FORWARD=PC_ACTOR_BASIS+24,  /* third column */
    PC_COMPONENT_VOLUME_RADIUS=PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS, /* i32 */
    PC_COMPONENT_FRAME=PC_ACTOR_MODEL+PC_SHAPE_FRAME,          /* i16 */
    PC_COMPONENT_DIRECTION=120,              /* three i32 */
    PC_COMPONENT_CADENCE=160,
    PC_COMPONENT_TARGET=PC_COMPONENT_CADENCE+PC_CADENCE_TARGET,
    PC_COMPONENT_TARGET_ID=PC_COMPONENT_CADENCE+PC_CADENCE_TARGET_ID,
    PC_COMPONENT_ANIMATION=PC_COMPONENT_CADENCE+PC_CADENCE_BYTES,
    PC_COMPONENT_ANIM_FRAME=PC_COMPONENT_ANIMATION+PC_ANIM_FRAME,
    PC_COMPONENT_VALUE=220,                  /* i16 scan argument */
    PC_COMPONENT_FIELD=222, PC_COMPONENT_FLAGS=223, /* u8 */
    PC_COMPONENT_SCAN_TARGET=224, PC_COMPONENT_SCAN_ID=228, /* u32 */
    PC_COMPONENT_RATE=232, PC_COMPONENT_RANGE=234, PC_COMPONENT_HOME=236, /* i16 */
    PC_COMPONENT_COUNTDOWN=240,              /* i16 in tracking mode */
    PC_COMPONENT_SPIN_ANGLE=240,             /* i16 in spinning mode */
    PC_COMPONENT_YAW=242, PC_COMPONENT_PITCH=244, /* i16 */
    PC_COMPONENT_EXTRA=256, PC_COMPONENT_LINK=260, /* actor pointers */
    PC_COMPONENT_MODELS=264,                 /* class 30, four model pointers */
    PC_COMPONENT_BYTES=280
};
static inline uint32_t pc_component_model(uint32_t actor,uint32_t slot) {
    return actor+PC_COMPONENT_MODELS+4*slot;
}

/* Only standalone models use these descriptor fields. A child shares
   the component descriptor, including its layer and scaled height. */
enum {
    PC_LINKED_DEF_LAYER=36, PC_LINKED_DEF_FLAGS=37, /* i8, u8 */
    PC_LINKED_DEF_YAW=38, PC_LINKED_DEF_HEIGHT=40   /* i16, i32 */
};

/* A linked model has its own clip state. fc_guest_linkinit clears its
   parent. component_links installs both ends of a live attachment. */
enum {
    PC_LINKED_ANIMATION=160,
    PC_LINKED_ANIM_FRAME=PC_LINKED_ANIMATION+PC_ANIM_FRAME,
    PC_LINKED_PARENT=180,             /* actor pointer, zero for standalone models */
    PC_LINKED_BYTES=184
};
#endif
