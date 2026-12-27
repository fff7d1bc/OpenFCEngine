/* Mission descriptors and their tagged resource chunks. */
#include "descriptor_list.h"
#include "game_pool.h"
#include "native_pool.h"
#include "platform/records.h"

uint32_t fc_chunk_header(uint32_t base,uint32_t bytes,uint32_t tag,uint32_t id) {
    return fc_pool_chunk(fc_get_u32,base,bytes,tag,id).header;
}

uint32_t fc_chunk_body(uint32_t base,uint32_t bytes,uint32_t tag,uint32_t id) {
    if (!id) return 0;
    /* A missing nonzero ID still skips a header at the final cursor. */
    FcChunkSearch hit=fc_pool_chunk(fc_get_u32,base,bytes,tag,id);
    return hit.cursor+PC_CHUNK_HEADER_BYTES;
}

void fc_add_descriptor(uint32_t entry) {
    fc_set_u32(entry+PC_RESOURCE_NEXT,0);
    fc_set_u32(entry+PC_RESOURCE_PREVIOUS,0);
    uint32_t tail=fc_get_u32(PC_DESCRIPTOR_TAIL);
    if (tail) {
        fc_set_u32(entry+PC_RESOURCE_PREVIOUS,tail);
        tail=fc_get_u32(PC_DESCRIPTOR_TAIL);
        fc_set_u32(tail+PC_RESOURCE_NEXT,entry);
        fc_set_u32(PC_DESCRIPTOR_TAIL,entry);
    } else {
        fc_set_u32(PC_DESCRIPTOR_TAIL,entry);
        fc_set_u32(PC_DESCRIPTOR_HEAD,entry);
    }
}

int fc_has_descriptor(uint32_t entry) {
    uint32_t node=fc_get_u32(PC_DESCRIPTOR_HEAD);
    if (!node) return 0;
    uint32_t tag=fc_get_u32(entry+PC_RESOURCE_TAG);
    do {
        if (fc_get_u32(node+PC_RESOURCE_TAG)==tag) {
            uint32_t id=fc_get_u32(node+PC_RESOURCE_ID);
            if (id==fc_get_u32(entry+PC_RESOURCE_ID)) return 1;
        }
        node=fc_get_u32(node+PC_RESOURCE_NEXT);
    } while (node);
    return 0;
}

uint32_t fc_find_descriptor(uint32_t tag,uint32_t id) {
    uint32_t node=fc_get_u32(PC_DESCRIPTOR_HEAD);
    while (node) {
        if (fc_get_u32(node+PC_RESOURCE_TAG)==tag &&
            fc_get_u32(node+PC_RESOURCE_ID)==id) break;
        node=fc_get_u32(node+PC_RESOURCE_NEXT);
    }
    return node;
}

/* The stream reader clears the reserved word at +8 before publishing a
   descriptor. No resource kind installs a finalizer. Preserve both link
   updates at either end of the list before releasing its allocation. */
void fc_release_descriptor(uint32_t entry) {
    uint32_t previous=fc_get_u32(entry+PC_RESOURCE_PREVIOUS);
    uint32_t next=fc_get_u32(entry+PC_RESOURCE_NEXT);
    if (previous) {
        fc_set_u32(previous+PC_RESOURCE_NEXT,next);
    } else {
        fc_set_u32(PC_DESCRIPTOR_HEAD,next);
        if (next) fc_set_u32(next+PC_RESOURCE_PREVIOUS,0);
    }
    next=fc_get_u32(entry+PC_RESOURCE_NEXT);
    previous=fc_get_u32(entry+PC_RESOURCE_PREVIOUS);
    if (next) {
        fc_set_u32(next+PC_RESOURCE_PREVIOUS,previous);
    } else {
        fc_set_u32(PC_DESCRIPTOR_TAIL,previous);
        if (previous) fc_set_u32(previous+PC_RESOURCE_NEXT,0);
    }
    fc_pool_free(entry);
}

void fc_clear_descriptors(void) {
    uint32_t entry=fc_get_u32(PC_DESCRIPTOR_HEAD);
    while (entry) {
        uint32_t next=fc_get_u32(entry+PC_RESOURCE_NEXT);
        fc_release_descriptor(entry);
        entry=next;
    }
    fc_set_u32(PC_DESCRIPTOR_HEAD,0);
    fc_set_u32(PC_DESCRIPTOR_TAIL,0);
}

/* The incoming RPNS descriptor supersedes the old descriptor with the
   same key. Publish the new data pointer only after registration. */
void fc_register_rpns(uint32_t entry) {
    if (fc_has_descriptor(entry)) {
        uint32_t id=fc_get_u32(entry+PC_RESOURCE_ID);
        uint32_t tag=fc_get_u32(entry+PC_RESOURCE_TAG);
        fc_release_descriptor(fc_find_descriptor(tag,id));
    }
    fc_add_descriptor(entry);
    fc_set_u32(PC_RPNS_BASE,fc_get_u32(entry));
}

void fc_discard_duplicate(uint32_t entry) {
    /* Traverse the list once more, then release only the incoming
       allocation. The original owner remains linked. */
    (void)fc_has_descriptor(entry);
    fc_pool_free(entry);
}
