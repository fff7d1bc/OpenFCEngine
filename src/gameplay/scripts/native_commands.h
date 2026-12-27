/* Commands shared by actors. Unknown messages stay in their slots so the
 * actor-specific update can see them. Nonpositive identities skip a visit. */
#ifndef FC_NATIVE_COMMANDS_H
#define FC_NATIVE_COMMANDS_H
#include <stdint.h>
#include "gameplay/combat/native_health.h"

typedef enum {
    FC_CMD_HEALTH_100=56, FC_CMD_CHANNEL, FC_CMD_CONTACT_DAMAGE, FC_CMD_FLAG_4,
    FC_CMD_DAMAGE, FC_CMD_RETIRE, FC_CMD_MARKER_STYLE, FC_CMD_GUARD, FC_CMD_FLAG_17,
    FC_CMD_HEALTH, FC_CMD_GROUP, FC_CMD_TEAM, FC_CMD_TEXTURE_ROW, FC_CMD_VISIBILITY,
    FC_CMD_REQUEST=100, FC_CMD_CANCEL=101
} FcActorCommand;
enum {
    FC_ACTOR_CHANNEL_ACTIVE=0x00400000u,
    FC_COMMAND_GUARD=FC_ACTOR_REJECT_HITS|FC_ACTOR_END_GUARD,
    FC_COMMAND_RETIRING=0x04000000u, FC_COMMAND_RETIRE_EXTRA=0x08000000u,
    FC_COMMAND_HIDDEN=32, FC_COMMAND_PART_LIMIT=4
};
typedef struct {
    unsigned count;
    int player_proxy;
} FcCommandLinks;
typedef enum { FC_SCAN_ACTOR, FC_SCAN_PROCESS, FC_SCAN_REMOVE, FC_SCAN_RETAIN,
               FC_SCAN_MORE, FC_SCAN_NEXT } FcCommandStep;

typedef struct {
    void *context;
    int (*begin_actor)(void *ctx);
    int (*next_actor)(void *ctx);
    uint8_t (*current)(void *ctx);
    uint8_t (*argument)(void *ctx);
    void (*apply)(void *ctx,FcActorCommand cmd,uint8_t value);
    void (*compact)(void *ctx);
    void (*advance)(void *ctx);
    int (*has_more)(void *ctx);
} FcCommandPass;

int fc_common_command(uint8_t code);
/* Additional recipients after the actor itself. Count physical slots,
   including gaps, and read each live pointer in order. */
FcCommandLinks fc_command_links(uint8_t actor_class,FcActorCommand cmd);
uint32_t fc_command_flags(FcActorCommand cmd,uint32_t flags,uint8_t value);
uint16_t fc_command_scaled_health(uint8_t value);
int fc_command_reads_health(uint8_t value);
uint16_t fc_command_damage(uint16_t health,uint8_t value);
int fc_command_hits(uint16_t amount);
void fc_process_commands(const FcCommandPass *pass,FcCommandStep start);
#endif
