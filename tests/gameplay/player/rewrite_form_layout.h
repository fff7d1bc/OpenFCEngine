/* The actor, its player record and the class-18 proxy have different
   layouts. The player record holds both the requested and current forms.
   The proxy and body sample the current form at separate call sites. */
#ifndef FC_REWRITE_FORM_LAYOUT_H
#define FC_REWRITE_FORM_LAYOUT_H
#include "gameplay/physics/rewrite_motion_layout.h"
#include "gameplay/physics/rewrite_contact_layout.h"

enum {
    PC_ACTOR_MOVE_REMAINDER=182,     /* bytes carried between active ticks */
    PC_ACTOR_POSE_REMAINDER=183,
    PC_ACTOR_FORM_MARKER=240,        /* i16, cleared on finalization and completion */
    PC_ACTOR_FORM_HEIGHT=242,        /* i16, previous vertical adjustment */
    PC_PROXY_ANIMATION=160,
    PC_PROXY_FRAME=PC_PROXY_ANIMATION+PC_ANIM_FRAME
};
enum {
    PC_PLAYER_FORM_TIME=40,          /* u32 elapsed per form, Assault only */
    PC_PLAYER_ACTIONS=48,            /* u32 retained across the form call */
    PC_PLAYER_FORM=173,              /* byte, signed for time accounting */
    PC_PLAYER_FORM_BLEND=188,        /* u32, may overshoot either endpoint */
    PC_PLAYER_FORM_DIRECTION=192,    /* i8 */
    PC_PLAYER_HOVER_TURN=194,        /* i16 turn accumulator */
    PC_PLAYER_HOVER_IDLE=220,        /* i16 idle duration */
    PC_PLAYER_DISPLACEMENT_X=224,    /* pending world displacement */
    PC_PLAYER_DISPLACEMENT_Y=228,
    PC_PLAYER_DISPLACEMENT_Z=232,
    PC_PLAYER_FORM_BLOCKED=326,      /* u8, toggle produces feedback */
    PC_PLAYER_REQUESTED_FORM=765,    /* u8 */
    PC_PLAYER_SUPPRESS_INPUT=784,    /* u8, gates movement and fire */
    PC_PLAYER_MAP_STATE=800,         /* u32 button latch */
    PC_PLAYER_BLINK=804              /* i16, positive selects blinking */
};
#endif
