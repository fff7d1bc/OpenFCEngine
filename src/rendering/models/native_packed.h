#ifndef FC_NATIVE_PACKED_H
#define FC_NATIVE_PACKED_H
#include "math/native_vector.h"

/* Packed models use three signed 16-bit components with an extra halfword.
   Offsets are bytes. Input and output can share storage. */
typedef struct {
    uint16_t (*read_half)(uint32_t);
    uint32_t (*read_word)(uint32_t);
    void (*write_half)(uint32_t,uint16_t);
    void (*write_word)(uint32_t,uint32_t);
} FcPackedIO;

typedef enum { FC_MODEL_WORLD, FC_MODEL_LOCAL, FC_MODEL_VECTOR } FcPackedMode;
typedef struct { uint32_t projected,translation,x_term; } FcModelPoint;
typedef struct { uint32_t coefficient[12],last_y,last_z; } FcModelBatch;

FcModelPoint fc_model_point(const FcPackedIO *io,uint32_t pose,uint32_t point,uint32_t out);
void fc_model_batch(const FcPackedIO *io,FcPackedMode mode,uint32_t pose,uint32_t points,
                    uint32_t out,uint32_t count,FcModelBatch *batch);
#endif
