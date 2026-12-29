/* Player protocol. All arguments and results are values. The simulation
   thread owns every C record and passes only live 32-bit arena keys.
   A generation survives hiding and is invalid before the block is freed. */
#ifndef FC_RUST_PLAYER_H
#define FC_RUST_PLAYER_H
#include <stddef.h>
#include <stdint.h>
#include "platform/player_exit.h"

int32_t fc_rs_players_begin(void);
int32_t fc_rs_players_end(void);
void fc_rs_players_shutdown(void);

static inline void fc_players_begin(void) {
    if (fc_rs_players_begin()!=1) fc_player_fatal("Player roster already in use");
}
static inline void fc_players_end(void) {
    if (fc_rs_players_end()!=1) fc_player_fatal("Player roster still live after sweep");
}

#endif
