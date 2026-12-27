#ifndef FC_PLAYER_SETUP_H
#define FC_PLAYER_SETUP_H
#include "gameplay/actors/actor_callbacks.h"

void fc_initialize_player(FcActorMessage message);
void fc_respawn_player(uint32_t actor);
void fc_apply_spawn_pose(uint32_t actor,uint32_t player,int16_t heading);
void fc_player_spawn(uint32_t source,uint32_t actor);
void fc_player_requests(uint32_t actor);

#endif
