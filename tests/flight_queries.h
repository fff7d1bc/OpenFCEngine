/* This test registration is copied. Its callbacks can observe a whole
   flight or supply a specific companion service for an isolated fixture. */
#ifndef FC_TEST_FLIGHT_QUERIES_H
#define FC_TEST_FLIGHT_QUERIES_H
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/ai/sky_captain_mode.h"
#include "gameplay/combat/actor_search.h"

typedef struct {
    uint32_t (*draw)(void);
    uint32_t (*find)(uint32_t,FcTargetQuery);
    uint32_t (*height)(uint32_t);
    void (*arm)(uint32_t,uint32_t);
    uint8_t (*service)(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);
    void (*retire)(uint32_t);
    void (*impact)(uint8_t,uint32_t,const void *,uint16_t,uint32_t);
    void (*home)(uint32_t,int);
    void (*decision)(uint32_t,int);
    void (*step)(uint32_t,uint32_t);
    void (*command)(uint32_t,const uint32_t *,const uint32_t *,int);
    void (*up)(uint32_t,const uint32_t *);
    void (*initial_goal)(uint32_t);
} FcFlightQueries;

void fc_test_flight(const FcFlightQueries *queries);
void fc_update_aircraft(uint32_t aircraft,uint32_t elapsed);
void fc_update_captain(uint32_t captain,uint32_t elapsed);
void fc_choose_captain_orders(uint32_t captain);

enum {
    FC_FLIGHT_NORMAL=0, FC_FLIGHT_RETURNING=1,
    FC_AIRCRAFT_FALLING=3, FC_AIRCRAFT_RISING=4, FC_AIRCRAFT_WAIT_RESET=5
};
#endif
