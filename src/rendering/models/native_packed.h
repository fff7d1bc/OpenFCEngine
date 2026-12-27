#ifndef FC_NATIVE_PACKED_H
#define FC_NATIVE_PACKED_H
#include "math/native_vector.h"

/* Packed models use three signed 16-bit components with an extra halfword.
   The pose contains nine coefficients followed by three translations.
   Sources and destinations can overlap, including an in-place batch. */
typedef enum { FC_MODEL_WORLD, FC_MODEL_LOCAL, FC_MODEL_VECTOR } FcPackedMode;
void fc_model_point(const void *pose,const void *point,void *out);
void fc_model_batch(FcPackedMode mode,const void *pose,const void *points,void *out,uint32_t count);

#endif
