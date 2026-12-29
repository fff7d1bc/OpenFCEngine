#ifndef FC_TEST_WRECKAGE_H
#define FC_TEST_WRECKAGE_H
#include "gameplay/actors/actor_catalog.h"
#include "gameplay/actors/wreckage.h"
#include <stddef.h>

void fc_trace_wreckage(void (*script)(uint32_t),void (*impact)(uint32_t,uint32_t));
uint8_t fc_wreckage_tag(enum FcActorHandler kind,int impact,uint32_t part,uint32_t view_x);
void fc_test_wreckage_samples(uint32_t mode,uint32_t part,uint32_t effect);
#endif
