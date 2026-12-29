#ifndef FC_TEST_ACTIVE_SLOTS_H
#define FC_TEST_ACTIVE_SLOTS_H
#include <stdint.h>

/* The selected length and the keys can change independently in a callback. */
void fc_test_reset_active(void);
uint32_t fc_test_active_count(void);
uint32_t fc_test_active_limit(void);
uint32_t fc_test_active_slot(uint32_t index);
void fc_test_set_active_count(uint32_t count);
void fc_test_set_active_limit(uint32_t limit);
void fc_test_set_active_slot(uint32_t index,uint32_t actor);
#endif
