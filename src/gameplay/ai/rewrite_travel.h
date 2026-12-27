#ifndef FC_REWRITE_TRAVEL_H
#define FC_REWRITE_TRAVEL_H
#include "gameplay/actors/actor_callbacks.h"

void fc_request_patrol_clip(uint32_t actor,uint32_t clip);
void fc_turn_patrol(uint32_t actor,uint32_t heading,uint32_t elapsed);
void fc_vehicle_encounter(FcActorMessage message);
void fc_follow_contact(uint32_t actor);
void fc_touch_grant(uint32_t pad,uint32_t entrant);
void fc_touch_capture_point(uint32_t point,uint32_t entrant);

/* Position and facing flags are independent. Refresh bounds for either. */
enum { FC_ROUTE_MOVED=1, FC_ROUTE_FACED=2 };
uint32_t fc_update_route(uint32_t route,uint32_t elapsed,uint32_t actor);
uint32_t fc_move_vehicle(uint32_t actor,uint32_t elapsed);
#endif
