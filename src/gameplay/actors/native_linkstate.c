#include "native_linkstate.h"
#include "gameplay/scripts/native_commands.h"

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
