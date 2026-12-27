#ifndef FC_REWRITE_VECTOR_H
#define FC_REWRITE_VECTOR_H
#include "platform/records.h"
#include "native_vector.h"

/* The remaining callers hold vectors in packed world records and local
   work buffers. Keep those memory accesses on their side of the math API. */
#include "normal_table.h"
static inline const volatile uint16_t *pc_norm_table(void) {
    return fc_game_pointer(fc_get_u32(PC_NORM_TABLE));
}
static inline FcVector pc_vector_at(uint32_t p) {
    FcVector v;
    v.x=fc_get_u32(p);
    v.y=fc_get_u32(p+4);
    v.z=fc_get_u32(p+8);
    return v;
}
static inline void pc_normalize_vector(uint32_t p) {
    FcVector v=pc_vector_at(p);
    if (fc_normalize(&v,pc_norm_table())) {
        fc_set_u32(p,v.x);
        fc_set_u32(p+4,v.y);
        fc_set_u32(p+8,v.z);
    }
}
static inline uint32_t pc_dot_product(uint32_t left,uint32_t right) {
    FcVector a,b;
    b.x=fc_get_u32(right);
    a.x=fc_get_u32(left);
    a.y=fc_get_u32(left+4);
    b.y=fc_get_u32(right+4);
    b.z=fc_get_u32(right+8);
    a.z=fc_get_u32(left+8);
    return fc_dot(a,b).sum;
}
#endif
