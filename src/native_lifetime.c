/* Geometry storage and height arithmetic independent of the call frame. */
#include "native_lifetime.h"

FcAreaMeshLayout fc_area_mesh_layout(int16_t requested) {
    /* Keep both roundings. First quantize to a step that covers an
       octant, then derive the number of segments the mesh will use. */
    unsigned step=requested>0 && requested<=512 ? 512u/(512u/requested) : 512u;
    unsigned n=512/step;
    return (FcAreaMeshLayout){step,n+1,2*n+1,2*n*(n+1)+1,2*n*n};
}

uint32_t fc_region_layer(int8_t selector) {
    if (!selector) return UINT32_MAX;
    if (selector==1) return UINT32_MAX-1;
    return (uint32_t)(selector-2);
}

int fc_cloud_bands(int8_t value) {
    if (value>7) return 7;
    if (value< -7) return -7;
    return value?value:1;
}

uint32_t fc_norm_table_entry(uint32_t root,int scale) {
    uint32_t mantissa=scale>0 ? root>>((unsigned)scale&31) : root;
    return (mantissa<<5)|(uint32_t)scale;
}

/* A section holds 17 columns of three signed heights per row. Each
   field cell covers two columns by two rows, across all three layers. */
int32_t fc_section_peak(FcHeightByte read,uint32_t source) {
    int peak=-128;
    for (unsigned i=0;i<6;i++) {
        int upper=(int8_t)read(source+i);
        int lower=(int8_t)read(source+i+51);
        if (upper>peak) peak=upper;
        if (lower>peak) peak=lower;
    }
    return peak;
}

/* Clamp rows in the caller, duplicate the border column here. Sampling
   order matters to the guest access log. Keep the unfiltered peak if the
   separable [1 2 1] filter would lower it. */
FcFieldSample fc_field_sample(FcHeightByte read,uint32_t previous,uint32_t row,
                              uint32_t next,int edge) {
    int center,sum;
    if (edge<0) {
        int up=(int8_t)read(previous);
        center=(int8_t)read(row);
        int down=(int8_t)read(next);
        int side=(int8_t)read(row+1);
        int lower=(int8_t)read(next+1);
        int upper=(int8_t)read(previous+1);
        sum=3*(up+2*center+down)+upper+2*side+lower;
    } else if (edge>0) {
        center=(int8_t)read(row);
        int up=(int8_t)read(previous);
        int side=(int8_t)read(row-1);
        int down=(int8_t)read(next);
        int upper=(int8_t)read(previous-1);
        int lower=(int8_t)read(next-1);
        sum=3*(up+2*center+down)+upper+2*side+lower;
    } else {
        center=(int8_t)read(row);
        int left=(int8_t)read(row-1);
        int up=(int8_t)read(previous);
        int down=(int8_t)read(next);
        int right=(int8_t)read(row+1);
        int ul=(int8_t)read(previous-1);
        int dl=(int8_t)read(next-1);
        int dr=(int8_t)read(next+1);
        int ur=(int8_t)read(previous+1);
        sum=4*center+2*(left+up+down+right)+ul+dl+dr+ur;
    }
    /* A convex sum of signed bytes stays in range. Round down even
       when the biased sum is negative. */
    int filtered=(sum+2048+8)/16-128;
    return (FcFieldSample){center,filtered};
}
