#include "native_genservice.h"
#include "gameplay/combat/native_health.h"
#include "math/native_integer.h"
#include "math/native_vector.h"

uint32_t fc_generator_bucket(uint32_t type,uint32_t fallback) {
    enum FcEffectBucket bucket=fc_effect_route(type).bucket;
    return bucket==FC_BUCKET_UNKNOWN?fallback:(uint32_t)bucket;
}

enum FcInjuryColumn fc_injury_column(uint32_t band) {
    /* A direct lookup can supply a full word outside the four bands. */
    switch (band) {
    case FC_HEALTH_BAND_CLEAR:return FC_INJURY_SKIP;
    case FC_HEALTH_BAND_HIGH:return FC_INJURY_HIGH;
    case FC_HEALTH_BAND_CRITICAL:return FC_INJURY_CRITICAL;
    default:return FC_INJURY_LOW;
    }
}

static uint32_t generator_product(uint32_t a,uint32_t b) {
    return fc_shift_signed(a*b,12);
}

void fc_generator_tables(FcGeneratorTables *out,const uint32_t unit[3],
                         uint32_t magnitude,int32_t count,int32_t strength) {
    uint32_t x=unit[0],y=unit[1],z=unit[2];
    uint32_t axes[2][3];
    uint32_t *first=axes[0];
    if ((int32_t)fc_magnitude32(x)<0xcccc) {
        first[0]=0;
        first[1]=0u-z;
        first[2]=y;
    } else if ((int32_t)fc_magnitude32(y)<0xcccc) {
        first[0]=z;
        first[1]=0;
        first[2]=0u-x;
    } else if ((int32_t)fc_magnitude32(z)<0xcccc) {
        first[0]=0u-y;
        first[1]=x;
        first[2]=0;
    } else {
        /* Only reachable with an unnormalized input. Preserve the three
           existing scratch words rather than manufacture a new axis. */
        for (unsigned j=0;j<3;j++) first[j]=out->walk[0][0][j];
    }
    uint32_t scale=fc_shift_signed((uint32_t)strength,7);
    int32_t distance=(int32_t)fc_shift_signed(magnitude,4);
    uint32_t segment=count?(uint32_t)(distance/count):0;
    for (unsigned j=0;j<3;j++) {
        out->transverse[j]=first[j];
        unsigned b=(j+1)%3,c=(j+2)%3;
        axes[1][j]=generator_product(unit[c],fc_shift_signed(first[b],4))
                  -generator_product(unit[b],fc_shift_signed(first[c],4));
        uint32_t step=fc_shift_signed(fc_shift_signed(unit[j],4)*segment,9);
        for (unsigned n=0;n<3;n++) out->along[n][j]=(n+1)*step;
        for (unsigned side=0;side<2;side++) {
            uint32_t start=0u-generator_product(scale,axes[side][j]);
            uint32_t half=fc_shift_signed(start,1);
            for (unsigned n=0;n<5;n++) out->walk[side][n][j]=start-n*half;
        }
    }
}

uint32_t fc_generator_jitter(uint32_t first,uint32_t second,uint32_t envelope) {
    return fc_shift_signed(fc_shift_signed(first+second,4)*envelope,8);
}

uint32_t fc_generator_speed(uint32_t jitter,uint32_t motion) {
    return generator_product(fc_shift_signed(jitter,4),motion);
}
