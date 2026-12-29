/* Observer declarations shared by launch and trigger fixtures. */
#ifndef FC_TEST_PROJECTILE_REQUESTS_H
#define FC_TEST_PROJECTILE_REQUESTS_H
#include "gameplay/weapons/projectile_launch.h"

/* Definition values are copied at launch. Child shots use the same
   fields reconstructed from their parent's current motion. */
typedef struct {
    uint16_t amount,spread,rate,acceleration,reach;
    uint8_t bands,channel;
} FcShotSpec;
typedef struct {
    FcShotSpec spec;
    uint32_t model,source,target,flags,options;
    const volatile uint32_t *position,*direction;
    uint16_t operand;
    uint8_t subtype,selector,effect;
} FcShotLaunch;

_Static_assert(sizeof(FcShotSpec)==12 && offsetof(FcShotSpec,bands)==10,"shot specification");
_Static_assert(sizeof(FcShotLaunch)==56 && offsetof(FcShotLaunch,position)==32 &&
               offsetof(FcShotLaunch,direction)==40 && offsetof(FcShotLaunch,operand)==48,
               "companion launch");

enum {
    FC_PROJECTILE_CHILD=3, FC_PROJECTILE_SPLIT=18, FC_PROJECTILE_FIELD=21,
    FC_FLIGHT_ENEMY_SCAN=255, FC_GUIDANCE_STRAIGHT=0, FC_GUIDANCE_TRACK=1,
    FC_GUIDANCE_RISE=2, FC_GUIDANCE_BIASED=3, FC_GUIDANCE_REACQUIRE=4,
    FC_SPLIT_PARENT=20, FC_SPLIT_CHILD=4, FC_SPLIT_HIT=8,
    FC_MINE_SETTLED=1, FC_MINE_TRIGGERED=2
};
uint32_t fc_test_launch_shot(const FcShotLaunch *shot);
uint32_t fc_launch_shot(const FcShotLaunch *launch);

typedef struct {
    uint32_t amount,slot,source,flags;
    volatile uint32_t *position;
} FcFieldLaunch;

FcShotSpec fc_shot_spec(uint32_t amount);
uint32_t fc_launch_mine(const FcFieldLaunch *launch,const volatile uint32_t velocity[3],int absolute);
uint32_t fc_launch_burst(const FcFieldLaunch *launch);
uint32_t fc_launch_split(const FcFieldLaunch *launch,uint32_t target,
                         const volatile uint32_t point[3],uint8_t subtype,uint8_t effect);
void fc_lead_point(const volatile uint32_t origin[3],volatile uint32_t out[3],
                   uint32_t speed,uint32_t reach,const volatile uint32_t target[3],
                   const volatile uint32_t direction[3],uint32_t motion);
void fc_high_arc(uint32_t speed,volatile uint32_t out[3],const volatile uint32_t origin[3],
                 const volatile uint32_t target[3],uint32_t gravity);

void fc_test_projectile_hooks(uint32_t (*capture)(const FcActorRequest *),
                              uint32_t (*draw)(void),
                              void (*debris)(uint32_t,const uint32_t *,uint32_t));
FcShotSpec fc_test_shot_spec(uint32_t amount);
uint32_t fc_test_launch_field(const FcFieldLaunch *launch,uint32_t mode,uint32_t target,
                              const volatile uint32_t point[3],uint8_t kind,uint8_t effect);
uint32_t fc_test_launch_debris(uint32_t model,const volatile uint32_t point[3],uint32_t actor);
#endif
