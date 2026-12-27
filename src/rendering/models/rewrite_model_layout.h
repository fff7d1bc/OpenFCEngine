/* Offsets in the PC model resource, in bytes. An instance points to
   this header at PC_SHAPE_MODEL. Decode replaces table indices with
   pointers to counts followed by frame pointers, all in place. */
#ifndef FC_REWRITE_MODEL_LAYOUT_H
#define FC_REWRITE_MODEL_LAYOUT_H
#include "native_modelsvc.h"
#include "gameplay/physics/rewrite_contact_layout.h"

/* Instance byte following the signed frame. Packet submission reads
   this once for the depth bias and the camera-transform request. */
enum { PC_SHAPE_DRAW_FLAGS=74 };

/* Rigid projection composes one matrix and transforms one light.
   The command producer reads the point and normal pointers afterwards.
   The extra widescreen pass restores these globals before handing back
   the original camera. Articulated parts also use the following slots. */
enum {
    MODEL_VERTEX_BASE=0x4a05b0, MODEL_NORMALS=0x4a05b4, MODEL_REFLECTION=0x4a05b8,
    MODEL_TRANSFORMS=0x4a05c0, MODEL_BASE_LIGHT=0x4a0740, MODEL_CLIP=0x4a074c,
    MODEL_POINTS=0x4a0f58, MODEL_LIGHT=0x4a0f60,
    PC_MATRIX_X=36, PC_MATRIX_Y=40, PC_MATRIX_Z=44, PC_MATRIX_BYTES=48,
    MODEL_COMMAND_BYTES=12
};

enum {
    PC_MODEL_MATERIAL_CHANNELS=8,              /* animated material list */
    PC_MODEL_FEATURES=PC_MODEL_CONTACT_FLAGS,   /* low 16 bits select box stride */
    PC_MODEL_CLIPS=16,                         /* counted 16-byte clip table */
    PC_MODEL_HIERARCHY=20, PC_MODEL_POSE_CHANNELS=24,
    PC_MODEL_VERTICES=28, PC_MODEL_NORMALS=32,
    PC_MODEL_LINKS=36, PC_MODEL_MATERIALS=40, PC_MODEL_RADII=44,
    PC_MODEL_SOCKET_INDICES=48, PC_MODEL_BOXES=PC_MODEL_CONTACT_BOXES, PC_MODEL_SHADE=56
};
enum {
    PC_MODEL_HAS_CHANNELS=0x01000000,
    PC_MODEL_ARTICULATED=0x02000000
};

/* The model producer and the wide camera's bounds checks walk the same
   part descriptors. A selector bit chooses an immediate value in place
   of a channel index. The high bit marks the last part. */
enum {
    PC_MODEL_SLOT=0, PC_MODEL_NORMAL_START=1, PC_MODEL_NORMAL_COUNT=2,
    PC_MODEL_POINT_START=3, PC_MODEL_POINT_COUNT=4,
    PC_MODEL_SELECTORS=7, PC_MODEL_COMPONENTS=8, PC_MODEL_DESCRIPTOR_BYTES=20
};

/* A frame table and each referenced geometry block begin with a count.
   The producer passes the signed 16-bit frame, already extended. */
static inline uint32_t pc_model_frame_offset(uint32_t frame) {
    return 4+4*frame;
}
static inline uint32_t pc_model_component_offset(FcModelComponent component) {
    return PC_MODEL_COMPONENTS+2*component;
}
static inline uint32_t pc_model_box_stride(uint32_t features) {
    return (features&0xffffu)<<PC_BOX_POSE_SHIFT;
}

static inline uint32_t pc_model_channel_flags(uint32_t features,int present) {
    return present?features|PC_MODEL_HAS_CHANNELS:features&~(uint32_t)PC_MODEL_HAS_CHANNELS;
}
#endif
