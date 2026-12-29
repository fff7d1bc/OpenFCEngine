#ifndef FC_FRAGMENT_QUERIES_H
#define FC_FRAGMENT_QUERIES_H
#include <stdint.h>

/* The optional placement is borrowed until this start call returns. */
int fc_start_fragments(uint32_t owner,const void *overrides);
void fc_free_fragment_owner(uint32_t owner);
#endif
