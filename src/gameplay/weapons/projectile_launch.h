#ifndef FC_PROJECTILE_LAUNCH_H
#define FC_PROJECTILE_LAUNCH_H
#include <stdint.h>

struct FcActorRequest;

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

typedef struct {
    uint32_t amount,slot,source,flags;
    volatile uint32_t *position;
} FcFieldLaunch;

FcShotSpec fc_shot_spec(uint32_t amount);
uint32_t fc_launch_shot(const FcShotLaunch *launch);
uint32_t fc_launch_mine(const FcFieldLaunch *launch,const volatile uint32_t velocity[3],int absolute);
uint32_t fc_launch_burst(const FcFieldLaunch *launch);
uint32_t fc_launch_split(const FcFieldLaunch *launch,uint32_t target,
                         const volatile uint32_t point[3],uint8_t subtype,uint8_t effect);
uint32_t fc_launch_debris(uint32_t model,const volatile uint32_t point[3],uint32_t actor);
void fc_initialize_shot(uint32_t actor,const struct FcActorRequest *request);
void fc_initialize_split(uint32_t actor,const struct FcActorRequest *request);
void fc_initialize_mine(uint32_t actor,const struct FcActorRequest *request);

void fc_high_arc(uint32_t speed,volatile uint32_t out[3],const volatile uint32_t origin[3],
                 const volatile uint32_t target[3],uint32_t gravity);
void fc_lead_point(const volatile uint32_t origin[3],volatile uint32_t out[3],
                   uint32_t speed,uint32_t reach,const volatile uint32_t target[3],
                   const volatile uint32_t direction[3],uint32_t motion);
#endif
