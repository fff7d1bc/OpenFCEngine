#include "native_commands.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/combat/native_health.h"

int fc_common_command(uint8_t code) {
    return (code>=FC_CMD_HEALTH_100 && code<=FC_CMD_VISIBILITY) ||
           code==FC_CMD_REQUEST || code==FC_CMD_CANCEL;
}

/* Command 56 sets health in hundreds on a carrier or squad and its parts.
   Command 65 writes the raw value to the addressed actor alone. Only
   texture row and visibility also follow the player's proxy. */
FcCommandLinks fc_command_links(uint8_t cls,FcActorCommand cmd) {
    switch (cmd) {
    case FC_CMD_TEXTURE_ROW: case FC_CMD_VISIBILITY:
        if (cls==FC_CLASS_PLAYER) return (FcCommandLinks){1,1};
        break;
    case FC_CMD_HEALTH_100:break;
    default:return (FcCommandLinks){0,0};
    }
    if (cls==FC_CLASS_CARRIER) return (FcCommandLinks){1,0};
    /* Squad detach uses a live count. These commands visit all four slots. */
    if (cls==FC_CLASS_SQUAD) return (FcCommandLinks){FC_COMMAND_PART_LIMIT,0};
    return (FcCommandLinks){0,0};
}

uint32_t fc_command_flags(FcActorCommand cmd,uint32_t flags,uint8_t v) {
    switch (cmd) {
    case FC_CMD_RETIRE:return flags|FC_COMMAND_RETIRING|(v==1?FC_COMMAND_RETIRE_EXTRA:0);
    case FC_CMD_GUARD:return v?flags|FC_COMMAND_GUARD:flags&~FC_COMMAND_GUARD;
    case FC_CMD_FLAG_17:return v?flags|0x20000u:flags&~0x20000u;
    case FC_CMD_FLAG_4:return v?flags&~4u:flags|4u;
    case FC_CMD_VISIBILITY:return v?flags&~FC_COMMAND_HIDDEN:flags|FC_COMMAND_HIDDEN;
    case FC_CMD_DAMAGE:return flags&~FC_COMMAND_GUARD;
    case FC_CMD_CHANNEL:return flags&~FC_ACTOR_CHANNEL_ACTIVE;
    default:return flags;
    }
}

uint16_t fc_command_scaled_health(uint8_t value) {
    return 100u*value;
}

int fc_command_reads_health(uint8_t value) {
    return value<=1;
}

/* Values zero and one ask to exceed the current health. At the maximum
   signed health the halfword wraps and no impact is delivered. */
uint16_t fc_command_damage(uint16_t health,uint8_t v) {
    if (!fc_command_reads_health(v)) return v;
    return health>INT16_MAX?0:(uint16_t)(health+1);
}

int fc_command_hits(uint16_t amount) {
    return fc_hit_positive(FC_HIT_IMPACT,amount);
}

static void drain(const FcCommandPass *p,FcCommandStep step) {
    for (;;) {
        if (step==FC_SCAN_PROCESS) {
            uint8_t code=p->current(p->context);
            uint8_t arg=p->argument(p->context);
            if (fc_common_command(code)) {
                p->apply(p->context,(FcActorCommand)code,arg);
                step=FC_SCAN_REMOVE;
            } else step=FC_SCAN_RETAIN;
        }
        if (step==FC_SCAN_REMOVE) p->compact(p->context);
        if (step==FC_SCAN_RETAIN) p->advance(p->context);
        if (!p->has_more(p->context)) return;
        step=FC_SCAN_PROCESS;
    }
}

void fc_process_commands(const FcCommandPass *p,FcCommandStep start) {
    /* The callback may have changed the count, the next actor or the
     * current queue. Re-evaluate each in order. Even retiring the current
     * actor leaves its remaining commands eligible for this pass. */
    do {
        if (start==FC_SCAN_ACTOR) {
            if (p->begin_actor(p->context)) drain(p,FC_SCAN_PROCESS);
        } else if (start!=FC_SCAN_NEXT) drain(p,start);
        start=FC_SCAN_ACTOR;
    } while (p->next_actor(p->context));
}
