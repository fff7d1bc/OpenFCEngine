/* Each dome owns its vertex and face lists. Projection borrows the
   terrain points and a mask buffer allocated once per mission. */
#ifndef FC_REWRITE_DOME_LAYOUT_H
#define FC_REWRITE_DOME_LAYOUT_H
#include "native_shape.h"

enum { PC_DOME_MASK_BUFFER=0x511c04, PC_DOME_MASK_BYTES=1024 };

enum {
    PC_DOME_VERTICES=0, PC_DOME_FACES=4,
    PC_DOME_FACE_COUNT=8, PC_DOME_VERTEX_COUNT=10,
    PC_DOME_COLUMN_STEPS=12, PC_DOME_ROW_STEPS=13,
    PC_DOME_POINTS=16, PC_DOME_MASKS=20,
    PC_DOME_FLAGS=24, PC_DOME_BYTES=28
};
#endif
