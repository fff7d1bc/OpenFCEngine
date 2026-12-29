/* Classes 20 and 28 attach class 21 parts. Their own definitions share
   the animated prefix but use the clip bytes for speed and heading. */
#ifndef FC_REWRITE_PART_LAYOUT_H
#define FC_REWRITE_PART_LAYOUT_H
#include "gameplay/scripts/native_commands.h"
#include "rewrite_animated_layout.h"
#include "rewrite_hinge_frame.h"

enum {
    PC_CARRIER_BYTES=PC_ACTOR_PARTS+4, PC_SQUAD_BYTES=PC_ACTOR_PARTS+4*FC_COMMAND_PART_LIMIT,
    PC_PART_MODEL_SLOTS=32, PC_PART_MODEL_STRIDE=8, /* pointers in the bundle */
    PC_OWNER_DEF_SPEED=72, PC_OWNER_DEF_HEADING=74, /* i16 */
    PC_OWNER_DEF_PART_FLAGS=76, /* one byte on a carrier, four on a squad */
    PC_CARRIER_DEF_BANDS=77, PC_SQUAD_DEF_BANDS=80,
    PC_SQUAD_DEF_CADENCE=68, PC_SQUAD_CADENCE_STRIDE=16 /* used from slot 1 */
};
#endif
