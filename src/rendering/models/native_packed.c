/* The model path multiplies signed halfwords by 32-bit coefficients.
   The accumulator wraps before the final shift. Keep the extra halfword
   of each packed vertex untouched. */
#include "native_packed.h"
static uint32_t component(const FcPackedIO *io,uint32_t p) {
    uint32_t u=io->read_half(p);
    return (u^0x8000u)-0x8000u;
}

FcModelPoint fc_model_point(const FcPackedIO *io,uint32_t pose,uint32_t point,uint32_t out) {
    /* The three matrix rows are sampled in different orders, interleaved
       with the destination stores. The pose may overlap the output. */
    uint32_t x=component(io,point);
    uint32_t y=component(io,point+2);
    uint32_t z=component(io,point+4);
    static const unsigned order[3][3]={{0,2,1},{1,2,0},{2,1,0}};
    FcModelPoint sample;
    for (unsigned j=0;j<3;j++) {
        uint32_t row[3];
        for (unsigned k=0;k<3;k++) {
            unsigned column=order[j][k];
            row[column]=io->read_word(pose+4*j+12*column);
        }
        sample.translation=io->read_word(pose+36+4*j);
        sample.x_term=x*row[0];
        sample.projected=fc_shift_signed(sample.x_term+y*row[1]+z*row[2],12);
        io->write_word(out+4*j,sample.projected+sample.translation);
    }
    return sample;
}

static void snapshot(const FcPackedIO *io,FcPackedMode mode,uint32_t pose,uint32_t *m) {
    static const unsigned local[]={1,0,2,4,5,6,7,8,9,3,10,11};
    static const unsigned linear[]={1,0,2,4,5,6,3,7,8};
    for (unsigned i=0;i<(mode==FC_MODEL_VECTOR?9u:12u);i++) {
        unsigned k=mode==FC_MODEL_WORLD?i:mode==FC_MODEL_LOCAL?local[i]:linear[i];
        uint32_t coefficient=io->read_word(pose+4*k);
        m[k]=mode==FC_MODEL_WORLD?coefficient:fc_shift_signed(coefficient,4);
    }
}

void fc_model_batch(const FcPackedIO *io,FcPackedMode mode,uint32_t pose,uint32_t points,
                    uint32_t out,uint32_t count,FcModelBatch *batch) {
    if (!count || count>>31) return;
    uint32_t *m=batch->coefficient;
    snapshot(io,mode,pose,m);
    for (uint32_t i=0;i<count;i++,points+=8) {
        uint32_t x,y,z;
        if (mode==FC_MODEL_WORLD) {
            y=component(io,points+2);
            z=component(io,points+4);
            x=component(io,points);
        } else {
            x=component(io,points);
            y=component(io,points+2);
            z=component(io,points+4);
        }
        uint32_t result[3];
        for (unsigned j=0;j<3;j++) {
            uint32_t dot=x*m[j]+y*m[j+3]+z*m[j+6];
            result[j]=fc_shift_signed(dot,12)+(mode==FC_MODEL_VECTOR?0:m[j+9]);
        }
        if (mode==FC_MODEL_WORLD) {
            for (unsigned j=0;j<3;j++) io->write_word(out+4*j,result[j]);
            out+=12;
        } else {
            unsigned second=mode==FC_MODEL_VECTOR?2:1,third=3-second;
            io->write_half(out,(uint16_t)result[0]);
            io->write_half(out+2*second,(uint16_t)result[second]);
            io->write_half(out+2*third,(uint16_t)result[third]);
            out+=8;
        }
        batch->last_y=y*m[5];
        batch->last_z=z*m[8];
    }
}
