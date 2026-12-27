#ifndef FC_REWRITE_SPAWNS_H
#define FC_REWRITE_SPAWNS_H
#include "native_spawns.h"

void fc_visit_spawns(FcSpawnSelection which,uint32_t selector,uint32_t method,uint32_t value);
void fc_service_spawns(uint32_t elapsed);

#ifdef FC_TEST_MISSION_SCRIPT
void fc_test_spawn(FcSpawnSelection which,uint32_t selector,uint32_t entry,uint32_t method,uint32_t value);
#endif
#endif
