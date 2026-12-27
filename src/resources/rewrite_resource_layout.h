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

/* While loading Cobj chunks the four lookup banks borrow consecutive
   ranges of the terrain point buffer. The pointers themselves are
   separate globals and do not follow the order of the ranges. */
enum {
    PC_COBJ_VERTEX_BANK=0x4a0574, PC_COBJ_NORMAL_BANK=0x4a059c,
    PC_COBJ_RADIUS_BANK=0x4a0594, PC_COBJ_REFERENCE_BANK=0x4a058c,
    PC_COBJ_BANK_CAPACITY=256, PC_COBJ_BANK_BYTES=4*PC_COBJ_BANK_CAPACITY
};

static inline uint32_t pc_resource_offset_slot(uint32_t descriptor,unsigned index) {
    return descriptor+PC_RESOURCE_OFFSETS+4*index;
}
#endif
