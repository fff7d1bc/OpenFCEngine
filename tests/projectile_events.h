/* Match the Rust handler's optional observations. Omitted entries run live. */
#ifndef FC_TEST_PROJECTILE_EVENTS_H
#define FC_TEST_PROJECTILE_EVENTS_H
#include "projectile_requests.h"
#include "gameplay/combat/actor_search.h"

typedef struct {
    uint32_t (*allocate)(uint32_t);
    void (*retire)(uint32_t);
    uint32_t (*height)(uint32_t);
    void (*impact)(uint8_t,uint32_t,const void *,uint16_t,uint32_t);
    uint32_t (*find)(uint32_t,FcTargetQuery);
    uint32_t (*nearest)(uint32_t,uint32_t,uint32_t,uint32_t);
    uint32_t (*launch)(const FcShotLaunch *);
    void (*area)(uint32_t,uint32_t,uint32_t,uint32_t);
} FcProjectileEvents;
void fc_test_projectile_events(FcProjectileEvents events);
void fc_test_split_explosion(uint32_t shell,uint32_t extra);
#endif
