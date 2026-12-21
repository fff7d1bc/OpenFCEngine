/* Fixed-point geometry. Buffers can be shared. A later lane must see a
   write to an earlier one, except for explicit input and matrix snapshots.
   Use separate statements for every ordered access. */
#include "native_geometry.h"

static uint32_t coarse_product(uint32_t a,uint32_t b) {
    return fc_shift_signed(fc_shift_signed(a,2)*fc_shift_signed(b,2),12);
}

FcCrossTerms fc_cross(const FcGeometry *io,uint32_t a,uint32_t b,uint32_t out) {
    /* The two low bits of both operands are lost before multiplying.
       Subtract only after the two wrapped products have been rounded. */
    uint32_t bz=io->read(b+8);
    uint32_t ay=io->read(a+4);
    uint32_t by=io->read(b+4);
    uint32_t az=io->read(a+8);
    io->write(out,coarse_product(ay,bz)-coarse_product(az,by));
    uint32_t bx=io->read(b);
    az=io->read(a+8);
    bz=io->read(b+8);
    uint32_t ax=io->read(a);
    io->write(out+4,coarse_product(az,bx)-coarse_product(ax,bz));
    ax=io->read(a);
    by=io->read(b+4);
    bx=io->read(b);
    ay=io->read(a+4);
    FcCrossTerms z={coarse_product(ax,by),coarse_product(ay,bx),fc_shift_signed(ay,2)};
    io->write(out+8,z.positive-z.negative);
    return z;
}

static FcVector copy_point(const FcGeometry *io,uint32_t src,uint32_t out) {
    FcVector p;
    p.x=io->read(src);
    io->write(out,p.x);
    p.y=io->read(src+4);
    io->write(out+4,p.y);
    p.z=io->read(src+8);
    io->write(out+8,p.z);
    return p;
}

FcVector fc_orientation(const FcGeometry *io,const FcBasisOps *ops,FcBasis kind,
                        uint32_t axis,uint32_t hint,uint32_t out) {
    /* Choose a perpendicular, normalize it, then complete a right-handed
       basis. The supplied axis retains its original length. */
    FcVector lateral={0};
    switch (kind) {
    case FC_FORWARD_UP: ops->cross(kind,hint,axis,out); break;
    case FC_UP_HEADING: ops->cross(kind,axis,hint,out); break;
    case FC_FORWARD: {
        lateral.x=io->read(axis+8);
        io->write(out+4,0);
        io->write(out,lateral.x);
        lateral.z=0u-io->read(axis);
        io->write(out+8,lateral.z);
        break;
    }
    case FC_SIDE_AXIS:
        io->write(out,0);
        lateral.y=0u-io->read(axis+8);
        io->write(out+4,lateral.y);
        lateral.z=io->read(axis);
        io->write(out+8,lateral.z);
        break;
    }
    ops->normalize(kind,out,lateral);
    if (kind==FC_UP_HEADING) {
        ops->cross(kind,out,axis,out+24);
        return copy_point(io,axis,out+12);
    }
    ops->cross(kind,axis,out,out+12);
    return copy_point(io,axis,out+24);
}

static FcVector read_point(const FcGeometry *io,uint32_t p) {
    FcVector v;
    v.x=io->read(p);
    v.y=io->read(p+4);
    v.z=io->read(p+8);
    return v;
}

static FcVector row_at(const FcGeometry *io,uint32_t p) {
    FcVector row;
    row.x=io->read(p);
    row.y=io->read(p+12);
    row.z=io->read(p+24);
    return row;
}

void fc_transform_points(const FcGeometry *io,uint32_t matrix,uint32_t points,
                         uint32_t out,uint32_t count,FcTransform *state) {
    if (!count || count>>31) return;
    for (unsigned j=0;j<3;j++) state->rows[j]=row_at(io,matrix+4*j);
    for (uint32_t i=0;i<count;i++) {
        state->input=read_point(io,points+12*i);
        for (unsigned j=0;j<3;j++) {
            state->last=fc_dot(state->rows[j],state->input);
            io->write(out+12*i+4*j,state->last.sum);
        }
    }
}

void fc_transform_point(const FcGeometry *io,uint32_t matrix,uint32_t point,
                        uint32_t out,FcTransform *state) {
    /* The single-point path samples the next row after writing the last
       result. Sharing space with the matrix is different from a batch. */
    state->input=read_point(io,point);
    for (unsigned j=0;j<3;j++) {
        state->rows[j]=row_at(io,matrix+4*j);
        state->last=fc_dot(state->rows[j],state->input);
        io->write(out+4*j,state->last.sum);
    }
}

FcVector fc_transpose(const FcGeometry *io,uint32_t matrix,uint32_t out) {
    FcVector row;
    for (unsigned j=0;j<3;j++) {
        row.x=io->read(matrix+4*j);
        io->write(out+12*j,row.x);
        row.y=io->read(matrix+4*j+12);
        io->write(out+12*j+4,row.y);
        row.z=io->read(matrix+4*j+24);
        io->write(out+12*j+8,row.z);
    }
    return row;
}

FcVector fc_reverse_translation(const FcGeometry *io,uint32_t out) {
    FcVector v=read_point(io,out);
    io->write(out,0u-v.x);
    io->write(out+4,0u-v.y);
    io->write(out+8,0u-v.z);
    return v;
}

static uint32_t difference(const FcGeometry *io,uint32_t a,uint32_t b) {
    uint32_t v=io->read(a);
    return v-io->read(b);
}

FcApproximation fc_separation(const FcGeometry *io,uint32_t a,uint32_t b) {
    FcVector delta;
    delta.x=difference(io,a,b);
    delta.y=difference(io,a+4,b+4);
    delta.z=difference(io,a+8,b+8);
    return fc_distance3(delta);
}

FcGroundDistance fc_ground_distance(const FcGeometry *io,uint32_t a,uint32_t b) {
    uint32_t x=difference(io,a,b);
    uint32_t z=difference(io,a+8,b+8);
    if (x>>31) x=0u-x;
    if (z>>31) z=0u-z;
    /* The sign of a wrapping difference selects the smaller magnitude. */
    uint32_t delta=x-z;
    uint32_t half=fc_shift_signed(delta>>31?x:z,1);
    return (FcGroundDistance){x,z,delta,half};
}

FcDirection fc_direction(const FcGeometry *io,uint32_t point) {
    FcVector v=read_point(io,point);
    uint32_t largest=fc_largest_component(v);
    int shift=0;
    if ((largest>>31) || largest<512) {
        shift=10;
        v=(FcVector){v.x<<10,v.y<<10,v.z<<10};
    } else if (largest>0x800000) {
        shift=-10;
        v=(FcVector){fc_shift_signed(v.x,10),fc_shift_signed(v.y,10),fc_shift_signed(v.z,10)};
    }
    return (FcDirection){v,fc_dot(v,v),largest,shift};
}

uint32_t fc_unit_factor(uint32_t length) {
    return (length>>31 || length<2) ? 0 : 0x80000000u/(length>>1);
}

FcScale fc_scale_point(const FcGeometry *io,uint32_t point,uint32_t factor,int planar) {
    uint32_t x=io->read(point);
    uint32_t y=io->read(point+4);
    io->write(point,fc_fixed_product(x,factor));
    FcScale last={y,fc_fixed_product(y,factor)};
    io->write(point+4,last.scaled);
    if (!planar) {
        uint32_t z=io->read(point+8);
        last=(FcScale){z,fc_fixed_product(z,factor)};
        io->write(point+8,last.scaled);
    }
    return last;
}

FcStep fc_step(const FcGeometry *io,uint32_t base,uint32_t direction,
               uint32_t factor,uint32_t out,int coarse) {
    FcStep p;
    for (unsigned i=0;i<12;i+=4) {
        p.direction=io->read(direction+i);
        p.offset=coarse?coarse_product(p.direction,factor):fc_fixed_product(p.direction,factor);
        p.base=io->read(base+i);
        io->write(out+i,p.base+p.offset);
    }
    return p;
}

uint32_t fc_listener_pose(const FcGeometry *io,uint32_t point,uint32_t heading,uint32_t out) {
    copy_point(io,point,out);
    /* Preserve signed remainder even when adding a turn wraps. */
    uint32_t angle=heading+4096;
    uint32_t wrapped=angle>>31 ? 0u-((0u-angle)&4095u) : angle&4095u;
    io->write(out+12,wrapped);
    return wrapped;
}
