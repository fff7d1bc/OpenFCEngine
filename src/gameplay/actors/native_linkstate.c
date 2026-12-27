#include "native_linkstate.h"
#include "gameplay/scripts/native_commands.h"

/* The old death paths shared temporary data with other work. A wreck
   with an impact of its own always received zero. Otherwise the byte
   came from the attached part's last impact, the last movement,
   the aiming component's script mode or a patrol's view center.
   Preserve those inputs explicitly for patrol contacts and recordings. */
static struct {
    uint32_t part;
    uint8_t effect, movement, retirement;
} wreckage;

void fc_begin_wreckage_tick(void) {
    wreckage.part=0;
    wreckage.effect=0;
    wreckage.movement=0;
    wreckage.retirement=0;
}

void fc_wreckage_motion(uint32_t value) {
    wreckage.movement=(uint8_t)value;
}

/* An aiming component leaves the basis key after a yaw-only turn.
   Any rotation on the other axes leaves the pitch, even for a flat
   spin. An identity rotation did not sample an axis at all. */
void fc_wreckage_rotation(uint32_t basis,uint32_t yaw,uint32_t pitch,uint32_t roll) {
    if ((pitch|roll)&4095) fc_wreckage_motion(pitch);
    else if (yaw&4095) fc_wreckage_motion(basis);
}

void fc_wreckage_script(enum FcRetirementScript mode) {
    wreckage.retirement=(uint8_t)mode;
}

void fc_wreckage_shell_trace(void) {
    /* A split shell's sweep overwrote the motion byte with the
       rounded major-axis crossing. Both a cell boundary and the
       no-crossing sentinel have a zero low byte. Only the half-unit
       rounding bias survives, including on an unobstructed sweep. */
    wreckage.movement=1u<<4;
}

void fc_wreckage_impact(uint32_t part,uint32_t effect) {
    wreckage.part=part;
    wreckage.effect=(uint8_t)effect;
}

uint8_t fc_wreckage_tag(enum FcActorHandler kind,int impact,uint32_t part,uint32_t view_x) {
    if (impact) return 0;
    switch (kind) {
    case FC_ACTOR_AIMING: return wreckage.retirement;
    case FC_ACTOR_CARRIER: return part && part==wreckage.part ? wreckage.effect : 0;
    case FC_ACTOR_LINKED_MODEL: return wreckage.movement;
    case FC_ACTOR_RIG: return (uint8_t)view_x;
    default: return 0;
    }
}

enum FcRetirementScript fc_retirement_script(uint32_t flags) {
    if (flags&FC_COMMAND_RETIRE_EXTRA) return FC_RETIRE_SCRIPT_BLOCKED;
    return (flags&FC_COMMAND_RETIRING)?FC_RETIRE_SCRIPT_COMMAND:FC_RETIRE_SCRIPT_DEFAULT;
}

enum { REMAINS_UNTIMED=0x800, REMAINS_PROP=0x1000 };

uint32_t fc_remains_duration(uint32_t flags) {
    if (!(flags&REMAINS_PROP)) return 0;
    return (flags&REMAINS_UNTIMED)?UINT32_MAX:FC_REMAINS_TIME;
}

/* Both class 23 descriptors reject hits. Common actor initialization
   therefore sets the end guard on the replacement. */
uint32_t fc_remains_descriptor_flags(uint32_t flags) {
    return (flags&REMAINS_PROP)?213:209;
}

uint32_t fc_frame_mode(uint32_t flags) {
    return (flags&0x80000?16:0)|(flags&0x8000?8:0)|(flags&0x10000?4:0);
}
