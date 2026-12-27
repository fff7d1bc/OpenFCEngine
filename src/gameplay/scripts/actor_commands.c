/* The active list can grow during the pass. A command may replace a
   later message, retire this actor or change a linked part. */
#include "audio/game_audio.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/native_actor_selection.h"
#include "gameplay/combat/native_health.h"
#include "native_commands.h"
#include "rewrite_messages.h"
#include "actor_inbox.h"
#include "platform/records.h"
#include "rendering/effects/actor_effects.h"

static void damage_actor(uint32_t actor,uint8_t value) {
    uint32_t flags=actor+PC_ACTOR_FLAGS;
    fc_set_u32(flags,fc_command_flags(FC_CMD_DAMAGE,fc_get_u32(flags),value));
    uint16_t health=fc_command_reads_health(value)?fc_get_u16(actor+PC_ACTOR_HEALTH):0;
    uint16_t amount=fc_command_damage(health,value);
    if (!fc_command_hits(amount)) return;

    FcActorImpact hit={.amount=amount,.kind=1};
    fc_actor_dispatch(fc_get_u32(actor+PC_ACTOR_METHOD),fc_impact_message(actor,&hit,0));
}

static void set_scaled_health(uint32_t actor,uint8_t value) {
    /* Command 56 uses the original class for every slot and leaves the
       player proxy alone. Command 65 writes one raw value only. */
    uint8_t kind=fc_get_u8(actor+PC_ACTOR_CLASS);
    uint16_t health=fc_command_scaled_health(value);
    fc_set_u16(actor+PC_ACTOR_HEALTH,health);
    unsigned count=fc_command_links(kind,FC_CMD_HEALTH_100).count;
    for (unsigned i=0;i<count;i++) {
        uint32_t part=fc_get_u32(actor+PC_ACTOR_PARTS+4*i);
        if (part) fc_set_u16(part+PC_ACTOR_HEALTH,health);
    }
}

/* Command 68 always returns to the start of the requested row,
   including on the player's visible proxy and linked squad parts. */
static void set_texture_row(uint32_t actor,uint8_t row) {
    fc_set_u8(actor+PC_ACTOR_U_SHIFT,0);
    fc_set_u8(actor+PC_ACTOR_V_SHIFT,row);
}
static void write_flags(uint32_t actor,FcActorCommand cmd,uint8_t value) {
    uint32_t p=actor+PC_ACTOR_FLAGS;
    fc_set_u32(p,fc_command_flags(cmd,fc_get_u32(p),value));
}
static void linked_command(uint32_t actor,FcActorCommand cmd,uint8_t value) {
    int texture=cmd==FC_CMD_TEXTURE_ROW;
    if (!texture) write_flags(actor,cmd,value);
    uint8_t kind=fc_get_u8(actor+PC_ACTOR_CLASS);
    if (texture) set_texture_row(actor,value);
    FcCommandLinks links=fc_command_links(kind,cmd);
    if (!links.count) return;
    /* Check for a live squad after each slot, including an empty one.
       A proxy uses its separate link on the player. */
    for (unsigned i=0;i<FC_COMMAND_PART_LIMIT;i++) {
        uint32_t slot=links.player_proxy?PC_ACTOR_PROXY:PC_ACTOR_PARTS+4*i;
        uint32_t part=fc_get_u32(actor+slot);
        if (part) {
            if (texture) set_texture_row(part,value);
            else write_flags(part,cmd,value);
        }
        if (fc_get_u8(actor+PC_ACTOR_CLASS)!=FC_CLASS_SQUAD) break;
        links=fc_command_links(FC_CLASS_SQUAD,cmd);
    }
}
static void set_channel(uint32_t actor,uint8_t value) {
    if (fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_ACTOR_CHANNEL_ACTIVE) {
        uint32_t handle=(uint32_t)(int32_t)(int8_t)fc_get_u8(actor+PC_ACTOR_CHANNEL_HANDLE);
        fc_stop_actor_sound(handle);
        write_flags(actor,FC_CMD_CHANNEL,value);
    }
    fc_set_u8(actor+PC_ACTOR_CHANNEL,value);
}
typedef struct {
    uint32_t index,actor;
    unsigned slot;
    uint8_t command;
} InboxScan;

static void apply_command(void *ctx,FcActorCommand cmd,uint8_t value) {
    uint32_t actor=((InboxScan *)ctx)->actor;
    switch (cmd) {
    case FC_CMD_HEALTH_100: set_scaled_health(actor,value); break;
    case FC_CMD_CHANNEL: set_channel(actor,value); break;
    case FC_CMD_CONTACT_DAMAGE: fc_set_u16(actor+PC_ACTOR_CONTACT_DAMAGE,value); break;
    case FC_CMD_DAMAGE: damage_actor(actor,value); break;
    case FC_CMD_RETIRE:
        write_flags(actor,cmd,0);
        if (value==1) write_flags(actor,cmd,1);
        fc_retire_actor(actor);
        break;
    case FC_CMD_MARKER_STYLE: fc_set_u8(actor+PC_ACTOR_MARKER_STYLE,value); break;
    case FC_CMD_GUARD: case FC_CMD_FLAG_4: case FC_CMD_FLAG_17:
        write_flags(actor,cmd,value);
        break;
    case FC_CMD_HEALTH: fc_set_u16(actor+PC_ACTOR_HEALTH,value); break;
    case FC_CMD_GROUP: fc_set_u8(actor+PC_ACTOR_GROUP,value); break;
    case FC_CMD_TEAM: fc_set_u8(actor+PC_ACTOR_TEAM,value); break;
    case FC_CMD_TEXTURE_ROW: case FC_CMD_VISIBILITY: linked_command(actor,cmd,value); break;
    case FC_CMD_REQUEST: case FC_CMD_CANCEL:
        fc_set_actor_effect(actor,value,cmd==FC_CMD_REQUEST);
        break;
    }
}

static int has_more(void *ctx) {
    InboxScan *scan=ctx;
    if (scan->slot>=FC_INBOX_SIZE) return 0;
    scan->command=fc_get_u8(pc_inbox_slot(scan->actor,scan->slot)+PC_MESSAGE_COMMAND);
    return scan->command!=0;
}
static int begin_actor(void *ctx) {
    InboxScan *scan=ctx;
    scan->actor=fc_get_u32(PC_ACTIVE_SLOTS+4*scan->index);
    scan->slot=0;
    return fc_active_identity(fc_get_u32(scan->actor+PC_ACTOR_ID)) && has_more(scan);
}
static int next_actor(void *ctx) {
    InboxScan *scan=ctx;
    return (int32_t)++scan->index<(int32_t)fc_get_u32(PC_ACTIVE_COUNT);
}
static uint8_t current_command(void *ctx) {
    return ((InboxScan *)ctx)->command;
}
static uint8_t command_argument(void *ctx) {
    const InboxScan *scan=ctx;
    return fc_get_u8(pc_inbox_slot(scan->actor,scan->slot)+PC_MESSAGE_ARGUMENT);
}
static void compact_command(void *ctx) {
    const InboxScan *scan=ctx;
    fc_remove_message(scan->actor,scan->slot);
}
static void keep_command(void *ctx) {
    ++((InboxScan *)ctx)->slot;
}

void fc_process_actor_commands(void) {
    if ((int32_t)fc_get_u32(PC_ACTIVE_COUNT)<=0) return;
    InboxScan scan={0};
    const FcCommandPass pass={
        &scan,begin_actor,next_actor,current_command,command_argument,
        apply_command,compact_command,keep_command,has_more
    };
    fc_process_commands(&pass,FC_SCAN_ACTOR);
}
