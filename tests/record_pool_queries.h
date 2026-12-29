#ifndef FC_RECORD_POOL_QUERIES_H
#define FC_RECORD_POOL_QUERIES_H
#include <stdint.h>

enum { PC_BOLT_POOL=0x4a2aa0 };

int fc_create_record_pool(uint32_t pool,uint32_t stride,unsigned count);
void fc_release_record_pool(uint32_t pool);
uint32_t fc_take_record(uint32_t pool);
void fc_return_record(uint32_t pool,uint32_t previous,uint32_t record);
#endif
