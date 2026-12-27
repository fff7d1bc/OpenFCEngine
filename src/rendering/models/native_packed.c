/* Signed halfwords multiplied by 32-bit coefficients. The accumulator
   wraps before the final shift. Preserve the spare halfword of a vertex. */
#include "native_packed.h"
#include <string.h>

static uint32_t component(const uint8_t *point) {
    int16_t value;
    memcpy(&value,point,sizeof value);
    return value;
}

static uint32_t coefficient(const uint8_t *pose,unsigned column) {
    uint32_t value;
    memcpy(&value,pose+4*column,sizeof value);
    return value;
}

void fc_model_point(const void *pose,const void *point,void *out) {
    const uint8_t *source=point;
    uint8_t *destination=out;
    uint32_t x=component(source),y=component(source+2),z=component(source+4);
    /* Each write can affect subsequent pose rows. */
    for (unsigned j=0;j<3;j++) {
        uint32_t dot=x*coefficient(pose,j)+y*coefficient(pose,j+3)+z*coefficient(pose,j+6);
        uint32_t projected=fc_shift_signed(dot,12)+coefficient(pose,j+9);
        memcpy(destination+4*j,&projected,sizeof projected);
    }
}

void fc_model_batch(FcPackedMode mode,const void *pose,const void *points,void *out,uint32_t count) {
    if ((int32_t)count<=0) return;
    uint32_t m[12]={0};
    for (unsigned j=0;j<(mode==FC_MODEL_VECTOR?9u:12u);j++) {
        uint32_t value=coefficient(pose,j);
        m[j]=mode==FC_MODEL_WORLD?value:fc_shift_signed(value,4);
    }
    const uint8_t *source=points;
    uint8_t *destination=out;
    for (uint32_t i=0;i<count;i++,source+=8) {
        uint32_t x=component(source),y=component(source+2),z=component(source+4);
        for (unsigned j=0;j<3;j++) {
            uint32_t dot=x*m[j]+y*m[j+3]+z*m[j+6];
            uint32_t result=fc_shift_signed(dot,12)+m[j+9];
            if (mode==FC_MODEL_WORLD) memcpy(destination+4*j,&result,sizeof result);
            else {
                uint16_t packed=(uint16_t)result;
                memcpy(destination+2*j,&packed,sizeof packed);
            }
        }
        destination+=mode==FC_MODEL_WORLD?12:8;
    }
}
