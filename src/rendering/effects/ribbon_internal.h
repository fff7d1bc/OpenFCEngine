#ifndef FC_RIBBON_INTERNAL_H
#define FC_RIBBON_INTERNAL_H
#include "ribbon.h"
#include "effect_pose.h"
#include "native_ribbon.h"
#include "rewrite_ribbon_layout.h"
#include "platform/records.h"
#include "math/native_geometry.h"

/* Local trails carry positions in the attached object's space. A
   relative world offset is added to the origin without rotating it. */
static inline int ribbon_local(uint32_t owner) {
    return fc_get_u16(owner+PC_FX_POLICY)&RIBBON_LOCAL_POLICY;
}
static inline void ribbon_tip(uint32_t owner,const uint32_t pose[12],uint32_t point[3]) {
    if (ribbon_local(owner)) {
        fc_transform_point(pose,fc_game_pointer(owner+PC_RIBBON_TRANSLATION),point);
        return;
    }
    int fixed=fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_FIXED_OFFSET;
    for (unsigned j=0;j<3;j++)
        point[j]=fc_get_u32(owner+PC_RIBBON_OFFSET+4*j)+(fixed?0:pose[9+j]);
}
#endif
