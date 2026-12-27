#ifndef FC_DESCRIPTOR_LIST_H
#define FC_DESCRIPTOR_LIST_H

#include <stdint.h>
#include "rewrite_resource_layout.h"

/* Registered resources share the mission queue's intrusive links. */
enum {
    PC_DESCRIPTOR_HEAD=0x4a2c4c, PC_DESCRIPTOR_TAIL=0x4a2c48,
    PC_RESOURCE_ID=28
};

uint32_t fc_chunk_header(uint32_t base,uint32_t bytes,uint32_t tag,uint32_t id);
uint32_t fc_chunk_body(uint32_t base,uint32_t bytes,uint32_t tag,uint32_t id);

void fc_add_descriptor(uint32_t entry);
int fc_has_descriptor(uint32_t entry);
uint32_t fc_find_descriptor(uint32_t tag,uint32_t id);
void fc_release_descriptor(uint32_t entry);
void fc_clear_descriptors(void);
void fc_register_rpns(uint32_t entry);
void fc_discard_duplicate(uint32_t entry);

#endif
