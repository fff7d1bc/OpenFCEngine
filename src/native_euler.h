#ifndef FC_NATIVE_EULER_H
#define FC_NATIVE_EULER_H
#include "native_angles.h"

/* The PC passes the Y rotation first, then X and Z. Each axis bit means
   the original angle was nonzero. A half turn still has a zero sine.
   For column vectors the world rotation is Y * X * Z. An attachment
   uses Z * Y * X, applying the rotation on the right first. */
enum { FC_EULER_Y=1, FC_EULER_X=2, FC_EULER_Z=4 };
typedef struct { uint32_t v[9]; } FcEulerMatrix; /* Three columns, 16.16 */
FcEulerMatrix fc_euler_matrix(int attachment,unsigned axes,FcSinCos y,FcSinCos x,FcSinCos z);
#endif
