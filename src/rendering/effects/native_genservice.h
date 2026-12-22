#ifndef FC_NATIVE_GENSERVICE_H
#define FC_NATIVE_GENSERVICE_H
#include <stdint.h>
#include "native_effect_bank.h"

/* Linking preserves a caller-supplied index for an unknown type.
   The creation path rejects that type before allocating an owner. */
uint32_t fc_generator_bucket(uint32_t type,uint32_t fallback);

/* Each channel starts with its ordinary impact ID. The next three IDs
   correspond to high, low and critical health. A clear band skips them. */
enum FcInjuryColumn {
    FC_INJURY_SKIP, FC_INJURY_HIGH, FC_INJURY_LOW, FC_INJURY_CRITICAL
};
enum FcInjuryColumn fc_injury_column(uint32_t band);

/* Along the strand, two independent transverse walks taper to the
   endpoint. The original does the signed shifts before each multiply. */
typedef struct {
    uint32_t transverse[3];
    uint32_t along[3][3];
    uint32_t walk[2][5][3];
} FcGeneratorTables;
void fc_generator_tables(FcGeneratorTables *out,const uint32_t unit[3],
                         uint32_t magnitude,int32_t count,int32_t strength);
uint32_t fc_generator_jitter(uint32_t first,uint32_t second,uint32_t envelope);
uint32_t fc_generator_speed(uint32_t jitter,uint32_t motion);

#endif
