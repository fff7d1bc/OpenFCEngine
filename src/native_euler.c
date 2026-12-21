#include "native_euler.h"
#include "native_integer.h"

/* Products use 14 fractional bits per factor. Round down only after
   combining terms and signs. Negating an already rounded product can
   move the result by one unit. All arithmetic wraps at 32 bits. */
static inline uint32_t to_column(uint32_t product) {
    return fc_asr32(product,12);
}

FcEulerMatrix fc_euler_matrix(int attachment,unsigned axes,FcSinCos y,FcSinCos x,FcSinCos z) {
    const uint32_t one=65536;
    /* An isolated rotation uses the full samples. Multiplying by an
       identity rotation would lose their two least significant bits. */
    switch (axes) {
    case 0:
        return (FcEulerMatrix){{one,0,0, 0,one,0, 0,0,one}};
    case FC_EULER_Y:
        return (FcEulerMatrix){{y.cosine,0,0u-y.sine, 0,one,0, y.sine,0,y.cosine}};
    case FC_EULER_X:
        return (FcEulerMatrix){{one,0,0, 0,x.cosine,x.sine, 0,0u-x.sine,x.cosine}};
    case FC_EULER_Z:
        return (FcEulerMatrix){{z.cosine,z.sine,0, 0u-z.sine,z.cosine,0, 0,0,one}};
    }

    /* The remaining cases mix full samples with products. Each line
       below is one column. World and attachment rotations compose in
       different orders when Z is present. */
    const uint32_t sy=fc_asr32(y.sine,2),cy=fc_asr32(y.cosine,2);
    const uint32_t sx=fc_asr32(x.sine,2),cx=fc_asr32(x.cosine,2);
    const uint32_t sz=fc_asr32(z.sine,2),cz=fc_asr32(z.cosine,2);
    switch (axes) {
    case FC_EULER_Y | FC_EULER_X:
        return (FcEulerMatrix){{
            y.cosine,0,0u-y.sine,
            to_column(sx*sy),x.cosine,to_column(sx*cy),
            to_column(cx*sy),0u-x.sine,to_column(cx*cy)}};
    case FC_EULER_Y | FC_EULER_Z:
        if (attachment)
            return (FcEulerMatrix){{
                to_column(cz*cy),to_column(sz*cy),0u-y.sine,
                0u-z.sine,z.cosine,0,
                to_column(cz*sy),to_column(sz*sy),y.cosine}};
        return (FcEulerMatrix){{
            to_column(cz*cy),z.sine,to_column(0u-cz*sy),
            to_column(0u-sz*cy),z.cosine,to_column(sz*sy),
            y.sine,0,y.cosine}};
    case FC_EULER_X | FC_EULER_Z:
        if (attachment)
            return (FcEulerMatrix){{
                z.cosine,z.sine,0,
                to_column(0u-sz*cx),to_column(cz*cx),x.sine,
                to_column(sz*sx),to_column(0u-cz*sx),x.cosine}};
        return (FcEulerMatrix){{
            z.cosine,to_column(sz*cx),to_column(sz*sx),
            0u-z.sine,to_column(cz*cx),to_column(cz*sx),
            0,0u-x.sine,x.cosine}};
    }

    /* Full rotations keep two intermediate products at 14 bits. */
    if (attachment) {
        uint32_t sx_sy=fc_asr32(sx*sy,14),cx_sy=fc_asr32(cx*sy,14);
        return (FcEulerMatrix){{
            to_column(cz*cy),to_column(sz*cy),0u-y.sine,
            to_column(sx_sy*cz-sz*cx),to_column(sx_sy*sz+cz*cx),to_column(sx*cy),
            to_column(cx_sy*cz+sz*sx),to_column(cx_sy*sz-cz*sx),to_column(cx*cy)}};
    }
    uint32_t sz_sx=fc_asr32(sz*sx,14),cz_sx=fc_asr32(cz*sx,14);
    return (FcEulerMatrix){{
        to_column(cz*cy+sz_sx*sy),to_column(sz*cx),to_column(sz_sx*cy-cz*sy),
        to_column(cz_sx*sy-sz*cy),to_column(cz*cx),to_column(cz_sx*cy+sz*sy),
        to_column(cx*sy),0u-x.sine,to_column(cx*cy)}};
}
