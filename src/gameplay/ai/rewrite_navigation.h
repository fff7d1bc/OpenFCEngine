#ifndef FC_REWRITE_NAVIGATION_H
#define FC_REWRITE_NAVIGATION_H
#include <stdint.h>

void fc_start_route(uint32_t config,uint32_t route,uint32_t graph_entry,uint32_t actor);
void fc_plan_route_segment(uint32_t route,uint32_t actor,int approaching);
void fc_sample_route_corner(uint32_t route,uint32_t distance,uint32_t actor);
int fc_update_route_altitude(uint32_t route,uint32_t elapsed,uint32_t actor);

#ifdef FC_TEST_ROUTE
void fc_test_route_corner(uint32_t route,uint32_t actor);
void fc_test_route_pick(uint32_t route,uint32_t actor,uint32_t junction,int complete);
void fc_test_route_plan(int approaching);
#endif
#ifdef FC_TEST_JUNCTION
void fc_test_route_draw(unsigned exit,unsigned leader);
void fc_test_route_scores(const int32_t scores[4]);
#endif
#endif
