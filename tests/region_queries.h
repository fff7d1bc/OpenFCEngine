/* Fixtures may observe one encounter, or replace a stage of the live search. */
#ifndef FC_TEST_REGION_QUERIES_H
#define FC_TEST_REGION_QUERIES_H
#include <stdint.h>

enum {
    FC_REGION_RETIRE_ACTOR=1, FC_REGION_REPEAT=2,
    FC_REGION_DISABLED=0x10, FC_REGION_CAMERA=0x40
};

void real_region_message(uint32_t id,uint32_t command,uint32_t value);
int fc_test_region_contact(uint32_t region,uint32_t actor,
                           uint32_t (*run)(uint32_t,uint32_t,uint32_t,uint32_t),
                           void (*retire)(uint32_t));
void fc_test_update_regions(uint32_t elapsed,uint32_t (*draw)(void),
                            int (*contact)(uint32_t,uint32_t),void (*release)(uint32_t));
#endif
