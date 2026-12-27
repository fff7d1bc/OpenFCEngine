#ifndef FC_REWRITE_FLIGHT_H
#define FC_REWRITE_FLIGHT_H
#include "gameplay/actors/actor_callbacks.h"

void fc_initialize_aircraft(FcActorMessage message);
void fc_choose_home_goal(uint32_t aircraft);
void fc_update_aircraft(uint32_t aircraft,uint32_t elapsed);
void fc_update_captain(uint32_t aircraft,uint32_t elapsed);
void fc_restart_captain(uint32_t aircraft);
void fc_restore_captain_health(uint32_t aircraft);

#ifdef FC_TEST_FLIGHT
void fc_test_home_goal(uint32_t aircraft,int complete);
void fc_test_aircraft_step(uint32_t aircraft,uint32_t elapsed);
#endif
#ifdef FC_TEST_STEERING
void fc_test_flight_vector(uint32_t aircraft,const uint32_t destination[3],
                           const uint32_t command[3],int ready);
void fc_test_flight_up(uint32_t aircraft,const uint32_t up[3]);
#endif
#endif
