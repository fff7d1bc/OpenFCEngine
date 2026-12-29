/* A script can observe which live entry matched before admission.
   The service fixture uses real creation or counts attempts alone. */
#ifndef FC_TEST_SPAWN_QUERIES_H
#define FC_TEST_SPAWN_QUERIES_H
#include <stdint.h>

enum { FC_SPAWN_SET_ENABLED=70, FC_SPAWN_REQUEST=71 };
typedef uint32_t FcSpawnSelection;
enum { FC_LOOKUP_ID, FC_LOOKUP_GROUP };

typedef void (*FcSpawnObserver)(FcSpawnSelection,uint32_t,uint32_t,uint32_t,uint32_t);
void fc_test_select_spawns(FcSpawnSelection which,uint32_t key,uint32_t method,uint32_t value,
                           FcSpawnObserver observe);
void fc_test_service_spawns(uint32_t elapsed);
void fc_test_spawn_attempts(uint32_t elapsed,void (*attempt)(uint32_t));
#ifdef FC_TEST_SPAWN_SELECTION
void fc_test_spawn(FcSpawnSelection which,uint32_t key,uint32_t entry,uint32_t method,uint32_t value);
static inline void fc_visit_spawns(FcSpawnSelection which,uint32_t key,uint32_t method,uint32_t value) {
    fc_test_select_spawns(which,key,method,value,fc_test_spawn);
}
#else
void fc_visit_spawns(FcSpawnSelection which,uint32_t key,uint32_t method,uint32_t value);
#endif
#endif
