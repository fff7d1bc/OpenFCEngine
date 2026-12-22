/* Rotate the three basis vectors by swapping and negating components.
   Quarter turns have exact results without using the matrix formulas. */
#include "math/native_euler.h"
#include <assert.h>

enum { ONE=65536 };
typedef struct { int x,y,z; } Direction;

static Direction turn(Direction v,unsigned axis,unsigned quarters) {
    while (quarters--) {
        switch (axis) {
        case FC_EULER_X: v=(Direction){v.x,-v.z,v.y}; break;
        case FC_EULER_Y: v=(Direction){v.z,v.y,-v.x}; break;
        case FC_EULER_Z: v=(Direction){-v.y,v.x,v.z}; break;
        }
    }
    return v;
}

static void check_quarters(int attachment,unsigned y,unsigned x,unsigned z) {
    const FcSinCos sample[]={{0,ONE},{ONE,0},{0,0u-ONE},{0u-ONE,0}};
    const Direction basis[]={{ONE,0,0},{0,ONE,0},{0,0,ONE}};
    unsigned mask=(y?1:0)|(x?2:0)|(z?4:0);
    FcEulerMatrix m=fc_euler_matrix(attachment,mask,sample[y],sample[x],sample[z]);
    for (unsigned column=0;column<3;column++) {
        Direction v=basis[column];
        if (!attachment) v=turn(v,FC_EULER_Z,z);
        v=turn(v,FC_EULER_X,x);
        v=turn(v,FC_EULER_Y,y);
        if (attachment) v=turn(v,FC_EULER_Z,z);
        assert(m.v[column*3]==(uint32_t)v.x);
        assert(m.v[column*3+1]==(uint32_t)v.y);
        assert(m.v[column*3+2]==(uint32_t)v.z);
    }
}

static void check_rounding(void) {
    FcSinCos y={7,65535},zero={0,ONE},half={0,0u-ONE},z={65535,7};
    FcEulerMatrix single=fc_euler_matrix(0,FC_EULER_Y,y,zero,zero);
    assert(single.v[0]==65535 && single.v[6]==7);
    /* A half turn activates the mixed path even though its sine is zero. */
    FcEulerMatrix mixed=fc_euler_matrix(0,FC_EULER_Y|FC_EULER_Z,y,zero,half);
    assert(mixed.v[0]==0u-65532 && mixed.v[6]==7);
    /* The tiny negative product rounds down to -1 rather than zero. */
    mixed=fc_euler_matrix(0,FC_EULER_Y|FC_EULER_Z,y,zero,z);
    assert(mixed.v[2]==UINT32_MAX && mixed.v[6]==7);
}

int main(void) {
    for (int attachment=0;attachment<=1;attachment++)
        for (unsigned y=0;y<4;y++)
            for (unsigned x=0;x<4;x++)
                for (unsigned z=0;z<4;z++)
                    check_quarters(attachment,y,x,z);
    check_rounding();
    return 0;
}
