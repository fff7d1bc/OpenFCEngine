/* PC pickup records and the award call's reused argument words. */
#ifndef FC_REWRITE_PICKUP_LAYOUT_H
#define FC_REWRITE_PICKUP_LAYOUT_H
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/rewrite_session_layout.h"

enum {
    PC_PICKUP_WORLD_EXTENT=104, PC_PICKUP_MAX_EXTENT=110, /* without a model */
    PC_PICKUP_EXTENT_X=180, PC_PICKUP_EXTENT_Y=184, PC_PICKUP_EXTENT_Z=188,
    PC_PICKUP_FILTER=192, PC_PICKUP_FILTER_VALUE=196, PC_PICKUP_HEADING=198,
    PC_PICKUP_PAYLOAD=200, PC_PICKUP_PERIOD=204, PC_PICKUP_ELAPSED=208,
    PC_PICKUP_ROTATION=212
};
enum {
    PC_PICKUP_DEF_LAYER=36, PC_PICKUP_DEF_FILTER=37, PC_PICKUP_DEF_FILTER_VALUE=38,
    PC_PICKUP_DEF_HEIGHT=40, PC_PICKUP_DEF_EXTENTS=42, /* three signed halfwords */
    PC_PICKUP_DEF_RATE=48, PC_PICKUP_DEF_PAYLOAD=52,
    PC_PICKUP_DEF_HEADING=56, PC_PICKUP_DEF_ROTATION=58
};

/* Relative to the frame after saving the four registers and the
   immediate bit. The last three aliases are live across child calls. */
enum {
    PC_AWARD_IMMEDIATE=16, PC_AWARD_ACTOR=24, PC_AWARD_PAYLOAD=28,
    PC_AWARD_AMOUNT=32, PC_AWARD_ELAPSED=36, PC_AWARD_PERIOD=40,
    PC_AWARD_CURSOR=PC_AWARD_ACTOR, PC_AWARD_RECIPIENT=PC_AWARD_ELAPSED,
    PC_AWARD_COUNT=PC_AWARD_PERIOD
};
#endif
