/* Each statement preserves one ordered access where records may overlap. */
#include "native_geometry.h"
#include "native_math.h"

static uint32_t coarse_product(uint32_t a,uint32_t b) {
    return fc_asr32(fc_asr32(a,2)*fc_asr32(b,2),12);
}

void fc_cross(const volatile uint32_t a[3],const volatile uint32_t b[3],
              volatile uint32_t out[3]) {
    /* The two low bits of both operands are lost before multiplying.
       Subtract only after the two wrapped products have been rounded. */
    uint32_t bz=b[2];
    uint32_t ay=a[1];
    uint32_t by=b[1];
    uint32_t az=a[2];
    out[0]=coarse_product(ay,bz)-coarse_product(az,by);
    uint32_t bx=b[0];
    az=a[2];
    bz=b[2];
    uint32_t ax=a[0];
    out[1]=coarse_product(az,bx)-coarse_product(ax,bz);
    ax=a[0];
    by=b[1];
    bx=b[0];
    ay=a[1];
    out[2]=coarse_product(ax,by)-coarse_product(ay,bx);
}

static void copy_point(const volatile uint32_t *src,volatile uint32_t *out) {
    out[0]=src[0];
    out[1]=src[1];
    out[2]=src[2];
}

static FcVector read_point(const volatile uint32_t *p) {
    FcVector v;
    v.x=p[0];
    v.y=p[1];
    v.z=p[2];
    return v;
}

static void write_point(volatile uint32_t *out,FcVector v) {
    out[0]=v.x;
    out[1]=v.y;
    out[2]=v.z;
}

void fc_orientation(FcBasis kind,const volatile uint32_t axis[3],
                    const volatile uint32_t *hint,volatile uint32_t out[9],
                    const volatile uint16_t *roots) {
    /* Choose a perpendicular, normalize it, then complete a right-handed
       basis. The supplied axis retains its original length. */
    switch (kind) {
    case FC_FORWARD_UP: fc_cross(hint,axis,out); break;
    case FC_UP_HEADING: fc_cross(axis,hint,out); break;
    case FC_FORWARD: {
        uint32_t x=axis[2];
        out[1]=0;
        out[0]=x;
        out[2]=0u-axis[0];
        break;
    }
    case FC_SIDE_AXIS:
        out[0]=0;
        out[1]=0u-axis[2];
        out[2]=axis[0];
        break;
    }
    FcVector lateral=read_point(out);
    if (fc_normalize(&lateral,roots)) write_point(out,lateral);
    if (kind==FC_UP_HEADING) {
        fc_cross(out,axis,out+6);
        copy_point(axis,out+3);
    } else {
        fc_cross(axis,out,out+3);
        copy_point(axis,out+6);
    }
}

static FcVector row_at(const volatile uint32_t *p) {
    FcVector row;
    row.x=p[0];
    row.y=p[3];
    row.z=p[6];
    return row;
}

void fc_transform_points(const volatile uint32_t matrix[9],const volatile uint32_t *points,
                         volatile uint32_t *out,uint32_t count) {
    if (!count || count>>31) return;
    FcVector rows[3];
    for (unsigned j=0;j<3;j++) rows[j]=row_at(matrix+j);
    for (uint32_t i=0;i<count;i++) {
        FcVector point=read_point(points+3*i);
        for (unsigned j=0;j<3;j++) out[3*i+j]=fc_dot(rows[j],point).sum;
    }
}

void fc_transform_point(const volatile uint32_t matrix[9],const volatile uint32_t point[3],
                        volatile uint32_t out[3]) {
    /* A batch saves the entire matrix. A single point samples each row
       after the preceding output was written, even on overlap. */
    FcVector input=read_point(point);
    for (unsigned j=0;j<3;j++) out[j]=fc_dot(row_at(matrix+j),input).sum;
}

void fc_transpose(const volatile uint32_t matrix[9],volatile uint32_t out[9]) {
    for (unsigned j=0;j<3;j++) {
        out[3*j]=matrix[j];
        out[3*j+1]=matrix[j+3];
        out[3*j+2]=matrix[j+6];
    }
}

void fc_invert_pose(const volatile uint32_t pose[12],volatile uint32_t out[12]) {
    fc_transpose(pose,out);
    fc_transform_point(out,pose+9,out+9);
    FcVector v=read_point(out+9);
    write_point(out+9,(FcVector){0u-v.x,0u-v.y,0u-v.z});
}

uint32_t fc_vector_length(const volatile uint32_t point[3]) {
    /* Fold XY first. This approximation differs from the direct 3D one. */
    uint32_t x=point[0];
    uint32_t y=point[1];
    uint32_t xy=fc_distance_value(fc_distance2(x,y));
    return fc_distance_value(fc_distance2(xy,point[2]));
}

static uint32_t difference(const volatile uint32_t *a,const volatile uint32_t *b) {
    uint32_t v=*a;
    return v-*b;
}

uint32_t fc_separation(const volatile uint32_t a[3],const volatile uint32_t b[3]) {
    FcVector delta;
    delta.x=difference(a,b);
    delta.y=difference(a+1,b+1);
    delta.z=difference(a+2,b+2);
    return fc_distance_value(fc_distance3(delta));
}

uint32_t fc_ground_distance(const volatile uint32_t a[3],const volatile uint32_t b[3]) {
    uint32_t x=fc_magnitude32(difference(a,b));
    uint32_t z=fc_magnitude32(difference(a+2,b+2));
    /* The sign of a wrapping difference selects the smaller magnitude. */
    uint32_t half=fc_asr32((x-z)>>31 ? x : z,1);
    return z-half+x;
}

static uint32_t unit_factor(uint32_t length) {
    return (length>>31 || length<2) ? 0 : 0x80000000u/(length>>1);
}

uint32_t fc_guidance(volatile uint32_t point[3]) {
    FcVector v=read_point(point);
    uint32_t largest=fc_largest_component(v);
    int shift=0;
    if ((largest>>31) || largest<512) {
        shift=10;
        v=(FcVector){v.x<<10,v.y<<10,v.z<<10};
    } else if (largest>0x800000) {
        shift=-10;
        v=(FcVector){fc_asr32(v.x,10),fc_asr32(v.y,10),fc_asr32(v.z,10)};
    }
    uint32_t length=fc_root_q16(fc_dot(v,v).sum);
    uint32_t factor=unit_factor(length);
    if (factor) write_point(point,fc_normalize_scale(v,factor));
    if (shift>0) return fc_asr32(length,10);
    if (shift<0) return length<<10;
    return length;
}

uint32_t fc_planar(volatile uint32_t point[2]) {
    uint32_t x=point[0];
    uint32_t y=point[1];
    uint32_t length=fc_root_q16(fc_fixed_product(x,x)+fc_fixed_product(y,y));
    uint32_t factor=unit_factor(length);
    if (factor) fc_scale_point(point,factor,FC_SCALE_XY);
    return length;
}

void fc_scale_point(volatile uint32_t *point,uint32_t factor,FcScaleAxes axes) {
    uint32_t x=point[0];
    uint32_t y=point[1];
    point[0]=fc_fixed_product(x,factor);
    point[1]=fc_fixed_product(y,factor);
    if (axes==FC_SCALE_XYZ) point[2]=fc_fixed_product(point[2],factor);
}

void fc_step(const volatile uint32_t base[3],const volatile uint32_t direction[3],
             uint32_t factor,volatile uint32_t out[3],FcStepPrecision precision) {
    for (unsigned i=0;i<3;i++) {
        uint32_t d=direction[i];
        uint32_t offset=precision==FC_STEP_COARSE ? coarse_product(d,factor) : fc_fixed_product(d,factor);
        out[i]=base[i]+offset;
    }
}

void fc_listener_pose(const volatile uint32_t point[3],uint32_t heading,volatile uint32_t out[4]) {
    copy_point(point,out);
    /* Preserve signed remainder even when adding a turn wraps. */
    uint32_t angle=heading+4096;
    out[3]=angle>>31 ? 0u-((0u-angle)&4095u) : angle&4095u;
}
