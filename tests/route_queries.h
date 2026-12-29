#ifndef FC_TEST_ROUTE_QUERIES_H
#define FC_TEST_ROUTE_QUERIES_H
#include "gameplay/ai/rewrite_route_layout.h"
#include "gameplay/combat/actor_search.h"

typedef struct {
    void (*start)(uint32_t,uint32_t,uint32_t,uint32_t);
    uint32_t (*update)(uint32_t,uint32_t,uint32_t);
    uint32_t (*draw)(void);
    uint32_t (*find)(uint32_t,FcTargetQuery);
    void (*retire)(uint32_t);
    void (*pose)(uint32_t);
    void (*plan)(int);
    void (*pick)(uint32_t,uint32_t,uint32_t,int);
    void (*corner)(uint32_t,uint32_t);
    void (*ballot)(unsigned,unsigned);
    void (*scores)(const int32_t *);
} FcRouteHooks;
void fc_test_routes(FcRouteHooks);
void fc_start_route(uint32_t config,uint32_t route,uint32_t entry,uint32_t actor);
uint32_t fc_update_route(uint32_t route,uint32_t elapsed,uint32_t actor);
void fc_plan_route_segment(uint32_t route,uint32_t actor,int approaching);
void fc_sample_route_corner(uint32_t route,int32_t distance,uint32_t actor);
int32_t fc_test_route_exit(uint32_t route,uint32_t actor,int32_t junction);
enum { FC_NODE_UNUSED=1023, FC_ROUTE_EXITS=4 };
enum {
    FC_ROUTE_ALLOW_RETURN=1, FC_ROUTE_QUARTER_SPEED=2,
    FC_ROUTE_ASCEND=16, FC_ROUTE_ENABLE_BANK=32, FC_ROUTE_STOP=64,
    FC_ROUTE_VERTICAL=FC_ROUTE_ASCEND|FC_ROUTE_STOP,
    FC_ROUTE_LOCK_PITCH=256, FC_ROUTE_REFRESH_POSE=512, FC_ROUTE_REVERSE=1024, FC_ROUTE_SNAP=2048,
    FC_ROUTE_LOCK_YAW=4096, FC_ROUTE_RETIRE_AT_END=32768, FC_ROUTE_TURN_SPEED=65536,
    FC_ROUTE_APPROACH=0x10000000, FC_ROUTE_DEPART=0x20000000,
    FC_ROUTE_TURN=FC_ROUTE_APPROACH|FC_ROUTE_DEPART
};
enum { FC_ROUTE_PENDING=-1, FC_ROUTE_NO_SUCCESSOR=-2, FC_ROUTE_BLOCKED=-3 };
#endif
