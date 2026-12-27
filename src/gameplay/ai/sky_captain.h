#ifndef FC_SKY_CAPTAIN_H
#define FC_SKY_CAPTAIN_H
#include <stdint.h>

void fc_choose_captain_orders(uint32_t aircraft);
void fc_set_captain_aim(uint32_t aircraft,uint32_t target);
void fc_set_captain_course(uint32_t aircraft,uint32_t target);
void fc_refresh_captain_goal(uint32_t aircraft);

#ifdef FC_TEST_FLIGHT
void fc_test_captain_decision(uint32_t aircraft,int complete);
#endif
#endif
