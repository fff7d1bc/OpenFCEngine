/* The decoded mesh owns the hierarchy and channels. Each pose selects
   ranges in the shared frame-zero arrays. The 48-byte matrices in
   scratch are temporary until this model's packets have been issued. */
#ifndef FC_REWRITE_MODELSVC_POSE_H
#define FC_REWRITE_MODELSVC_POSE_H
#include "native_modelsvc.h"
#include "rewrite_model_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rewrite_modelsvc_material.h"  /* FcModelFields */

enum {
    PC_PIECE_X=0, PC_PIECE_Y=2, PC_PIECE_Z=4,
    PC_PIECE_TURN_X=12, PC_PIECE_TURN_Y=14, PC_PIECE_MOTION_BYTES=20
};
enum {
    PC_MODEL_IDENTITY=0x48c158, PC_MODEL_NORMAL_DATA=0x4a0758
};

/* Slot n inherits from slot n-1, including a zero slot supplied by
   the caller. Keep the byte displacement for the child handoff. */
typedef struct { uint32_t offset,parent,matrix; } PcModelSlot;
static inline PcModelSlot pc_model_slot(uint32_t base,uint32_t slot) {
    uint32_t offset=PC_MATRIX_BYTES*slot;
    uint32_t matrix=base+offset;
    return (PcModelSlot){offset,matrix-PC_MATRIX_BYTES,matrix};
}

/* Both arrays use eight-byte records. The clip pass needs a fresh
   starting index after transformation and only one mask byte per point. */
typedef struct { uint32_t offset,destination,count; } PcModelRange;
static inline PcModelRange pc_model_range(uint32_t destination,uint8_t first,uint8_t count) {
    uint32_t offset=first*PC_POINT_BYTES;
    return (PcModelRange){offset,destination+offset,count};
}
static inline uint32_t pc_model_source(uint32_t block,PcModelRange range) {
    return block+4+range.offset;
}
typedef struct { uint32_t points,masks; } PcModelClip;
static inline PcModelClip pc_model_clip(uint32_t points,uint32_t masks,uint8_t first) {
    return (PcModelClip){points+PC_POINT_BYTES*first,masks+first};
}

/* The camera pointer and model matrix live in mutable PC storage.
   Snapshot the three translation words together, then reread each
   component as it is shifted. The child may overwrite the same words. */
typedef struct { FcModelVector saved; uint32_t last_shift; } PcModelView;
static inline PcModelView pc_model_relative(const FcModelFields *io,uint32_t translation,
                                            uint32_t camera) {
    PcModelView v;
    v.saved.x=io->read(translation,4);
    v.saved.y=io->read(translation+4,4);
    v.saved.z=io->read(translation+8,4);
    for (unsigned i=0;i<3;i++) {
        if (i) camera=io->read(PC_VIEW,4);
        v.last_shift=io->read(camera+PC_VIEW_EYE+4*i,4);
        uint32_t at=translation+4*i;
        uint32_t value=io->read(at,4);
        io->write(at,value-v.last_shift,4);
    }
    return v;
}
static inline void pc_model_restore(const FcModelFields *io,uint32_t translation,FcModelVector world) {
    io->write(translation,world.x,4);
    io->write(translation+4,world.y,4);
    io->write(translation+8,world.z,4);
}
#endif
