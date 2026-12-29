/* The loader links descriptors into a queue before dispatching by tag.
   The three offsets in a descriptor use the shared RPNS base. The
   programs inside tFUN rows use their own tEXT body instead. */
#ifndef FC_REWRITE_RESOURCE_LAYOUT_H
#define FC_REWRITE_RESOURCE_LAYOUT_H
#include <stdint.h>

enum {
    PC_RESOURCE_NEXT=12, PC_RESOURCE_PREVIOUS=16, PC_RESOURCE_TAG=24,
    PC_RESOURCE_OFFSETS=36, PC_RPNS_BASE=0x511f74,
    PC_CHUNK_SPAN=4, PC_CHUNK_HEADER_BYTES=12
};

static inline uint32_t pc_resource_offset_slot(uint32_t descriptor,unsigned index) {
    return descriptor+PC_RESOURCE_OFFSETS+4*index;
}
#endif
