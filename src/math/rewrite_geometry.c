/* Calling convention for the geometry layer. The portable routines
   know neither guest registers nor stack layout. Keep nested entry points
   intact so a single routine can be switched on and verified by itself. */
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "rewrite_spatial.h"
#include "native_geometry.h"

static uint32_t load_component(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
static void save_component(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}
static const FcGeometry spatial_io={load_component,save_component};

static void sum_flags(uint32_t a,uint32_t b) {
    g_flag_k=FK_ADD;
    g_flag_a=a;
    g_flag_b=b;
    g_flag_cf=a+b<a;
}
static void difference_flags(uint32_t a,uint32_t b) {
    g_flag_k=FK_CMP;
    g_flag_a=a;
    g_flag_b=b;
    g_flag_cf=a<b;
}
static void logical_flags(uint32_t value) {
    g_flag_k=FK_TEST;
    g_flag_a=g_flag_b=value;
    g_flag_cf=0;
}
static void child(void (*fn)(void),unsigned count,uint32_t a,uint32_t b,uint32_t c) {
    uint32_t parent=g_cur_func;
    uint32_t start=g_esp-4*count;
    if (count==3) MEM32(start+8)=c;
    if (count>=2) MEM32(start+4)=b;
    MEM32(start)=a;
    MEM32(start-4)=RECOMP_RETADDR;
    g_esp=start-4;
    fn();
    g_cur_func=parent;
    sum_flags(g_esp,4*count);
    g_esp+=4*count;
}

void fc_guest_cross(void) {
    uint32_t sp=g_esp;
    uint32_t a=MEM32(sp+4),b=MEM32(sp+8),out=MEM32(sp+12);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    FcCrossTerms z=fc_cross(&spatial_io,a,b,out);
    g_eax=z.reduced_y;
    g_ecx=z.negative;
    g_edx=out;
    difference_flags(z.positive,z.negative);
    g_esp=sp+4;
}

static void perpendicular(FcBasis kind,uint32_t a,uint32_t b,uint32_t out) {
    if (kind==FC_FORWARD || kind==FC_SIDE_AXIS) g_edx=out;
    else if (out!=g_esi) g_ecx=out;
    child(FC_ENTRY(fc_guest_cross),3,a,b,out);
}
static void unit_length(FcBasis kind,uint32_t p,FcVector lateral) {
    if (kind==FC_FORWARD || kind==FC_SIDE_AXIS) {
        g_eax=kind==FC_FORWARD?lateral.x:lateral.y;
        g_ecx=lateral.z;
        difference_flags(0,0u-(kind==FC_FORWARD?g_ecx:g_eax));
    }
    child(FC_ENTRY(fc_guest_normalize),1,p,0,0);
}
static void basis(FcBasis kind,int with_hint) {
    static const FcBasisOps ops={perpendicular,unit_length};
    uint32_t sp=g_esp,axis=MEM32(sp+4);
    uint32_t hint=with_hint?MEM32(sp+8):0;
    if (with_hint) g_eax=hint;
    uint32_t out=MEM32(sp+(with_hint?12:8));
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_esi=out;
    g_edi=axis;
    g_esp=sp-8;
    FcVector p=fc_orientation(&spatial_io,&ops,kind,axis,hint,out);
    if (with_hint) {
        g_edx=p.x; g_eax=p.y; g_ecx=p.z;
    } else {
        g_eax=p.x; g_ecx=p.y; g_edx=p.z;
    }
    g_esi=MEM32(sp-4);
    g_edi=MEM32(sp-8);
    g_esp=sp+4;
}
void fc_guest_forward_up(void) { basis(FC_FORWARD_UP,1); }
void fc_guest_forward(void) { basis(FC_FORWARD,0); }
void fc_guest_up_heading(void) { basis(FC_UP_HEADING,1); }
void fc_guest_side_axis(void) { basis(FC_SIDE_AXIS,0); }

void fc_guest_transform_many(void) {
    uint32_t sp=g_esp,count=MEM32(sp+16);
    MEM32(sp-4)=g_ebp;
    g_ecx=count;
    logical_flags(count);
    if (count && !(count>>31)) {
        uint32_t matrix=MEM32(sp+4),in=MEM32(sp+8),out=MEM32(sp+12);
        MEM32(sp-48)=g_edi;
        MEM32(sp-52)=g_esi;
        MEM32(sp-56)=g_ebx;
        FcTransform state;
        fc_transform_points(&spatial_io,matrix,in,out,count,&state);
        for (unsigned j=0;j<3;j++) {
            MEM32(sp-8-12*j)=state.rows[j].x;
            MEM32(sp-12-12*j)=state.rows[j].y;
            MEM32(sp-16-12*j)=state.rows[j].z;
        }
        MEM32(sp-44)=0;
        MEM32(sp+16)=state.input.x;
        MEM32(sp+4)=state.input.y;
        MEM32(sp+12)=state.input.z;
        g_eax=0;
        g_ecx=in+12*count;
        g_edx=state.last.product.z&0xffff0000u;
        /* Decrement preserves the carry of the final addition. */
        g_flag_k=FK_DEC;
        g_flag_a=g_flag_b=1;
        g_flag_cf=state.last.sum<state.last.product.x;
    }
    g_esp=sp+4;
}

void fc_guest_transform_one(void) {
    uint32_t sp=g_esp,matrix=MEM32(sp+4),in=MEM32(sp+8),out=MEM32(sp+12);
    MEM32(sp-4)=g_ebp;
    MEM32(sp-16)=g_ebx;
    MEM32(sp-20)=g_esi;
    MEM32(sp-24)=g_edi;
    FcTransform state;
    fc_transform_point(&spatial_io,matrix,in,out,&state);
    MEM32(sp-8)=state.input.y;
    MEM32(sp-12)=state.input.z;
    MEM32(sp+4)=state.rows[2].x;
    MEM32(sp+8)=state.rows[2].z;
    g_eax=state.last.sum;
    g_ecx=state.rows[2].z;
    g_edx=state.last.product.z&0xffff0000u;
    sum_flags(state.last.product.z+state.last.product.y,state.last.product.x);
    g_esp=sp+4;
}
void fc_guest_transpose(void) {
    uint32_t sp=g_esp,in=MEM32(sp+4),out=MEM32(sp+8);
    FcVector row=fc_transpose(&spatial_io,in,out);
    g_eax=row.z;
    g_ecx=out;
    g_edx=row.y;
    g_esp=sp+4;
}
void fc_guest_invert_pose(void) {
    uint32_t sp=g_esp,in=MEM32(sp+4),out=MEM32(sp+8);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_ebx=in;
    g_edi=out;
    g_esp=sp-12;
    child(FC_ENTRY(fc_guest_transpose),2,in,out,0);
    g_esi=out+36;
    g_ebx=in+36;
    sum_flags(in,36);
    child(FC_ENTRY(fc_guest_transform_one),3,out,in+36,out+36);
    FcVector v=fc_reverse_translation(&spatial_io,out+36);
    g_eax=0u-v.x;
    g_ecx=0u-v.y;
    g_edx=0u-v.z;
    difference_flags(0,v.z);
    g_ebx=MEM32(sp-4);
    g_esi=MEM32(sp-8);
    g_edi=MEM32(sp-12);
    g_esp=sp+4;
}

void fc_guest_length(void) {
    /* Fold XY first, then combine the approximation with Z. */
    uint32_t sp=g_esp,p=MEM32(sp+4);
    MEM32(sp-12)=g_esi;
    g_esi=p;
    g_esp=sp-12;
    difference_flags(sp,8);
    child(FC_ENTRY(fc_guest_distance2),1,p,0,0);
    MEM32(sp-8)=g_eax;
    g_eax=load_component(p+8);
    g_ecx=sp-8;
    MEM32(sp-4)=g_eax;
    child(FC_ENTRY(fc_guest_distance2),1,sp-8,0,0);
    g_esi=MEM32(sp-12);
    sum_flags(sp-8,8);
    g_esp=sp+4;
}

void fc_guest_separation(void) {
    uint32_t sp=g_esp,a=MEM32(sp+4),b=MEM32(sp+8);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    FcApproximation d=fc_separation(&spatial_io,a,b);
    g_eax=d.correction+d.major;
    g_ecx=d.major;
    g_edx=d.minor;
    sum_flags(d.correction,d.major);
    g_esp=sp+4;
}
void fc_guest_ground_separation(void) {
    uint32_t sp=g_esp,a=MEM32(sp+4),b=MEM32(sp+8);
    MEM32(sp-4)=g_esi;
    FcGroundDistance d=fc_ground_distance(&spatial_io,a,b);
    g_eax=d.z-d.half+d.x;
    g_ecx=d.x;
    g_edx=d.delta;
    sum_flags(d.z-d.half,d.x);
    g_esp=sp+4;
}

void fc_guest_guidance(void) {
    uint32_t sp=g_esp,p=MEM32(sp+4);
    MEM32(sp-4)=g_ebp;
    MEM32(sp-20)=g_ebx;
    MEM32(sp-24)=g_esi;
    MEM32(sp-28)=g_edi;
    FcDirection d=fc_direction(&spatial_io,p);
    MEM32(sp-12)=d.scaled.x;
    MEM32(sp-8)=d.scaled.y;
    MEM32(sp+4)=d.scaled.z;
    g_ebp=sp-4;
    g_ebx=d.largest;
    g_esi=p;
    g_edi=d.squares.product.y;
    g_esp=sp-28;
    g_eax=d.squares.sum;
    g_ecx=d.squares.product.x;
    g_edx=d.squares.product.z&0xffff0000u;
    sum_flags(d.squares.product.z+d.squares.product.y,d.squares.product.x);
    child(FC_ENTRY(fc_guest_sqrt_q16),1,g_eax,0,0);
    uint32_t length=g_eax;
    uint32_t factor=fc_unit_factor(length);
    if (factor) {
        MEM32(sp-16)=factor;
        FcVector result=fc_normalize_scale(d.scaled,factor);
        save_component(p,result.x);
        save_component(p+4,result.y);
        save_component(p+8,result.z);
        g_edx=result.z&0xffff0000u;
    }
    if (d.shift) {
        g_eax=d.shift>0?fc_shift_signed(length,10):length<<10;
        g_flag_cf=(length>>(d.shift>0?9:22))&1u;
        g_flag_k=FK_EFLAGS;
        g_flag_a=recomp_flags_pack(g_eax,g_flag_cf,0,0);
        g_flag_b=0;
    } else {
        difference_flags(d.largest,0x800000);
    }
    g_ecx=g_eax;
    g_ebp=MEM32(sp-4);
    g_ebx=MEM32(sp-20);
    g_esi=MEM32(sp-24);
    g_edi=MEM32(sp-28);
    g_esp=sp+4;
}

void fc_guest_planar(void) {
    uint32_t sp=g_esp,p=MEM32(sp+4);
    MEM32(sp-4)=g_ebp;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    uint32_t x=load_component(p);
    uint32_t y=load_component(p+4);
    MEM32(sp-8)=MEM32(sp+4)=y;
    g_ebp=sp-4;
    g_edi=p;
    g_esp=sp-16;
    g_ecx=fc_fixed_product(x,x);
    uint32_t square=fc_fixed_product(y,y);
    g_edx=square&0xffff0000u;
    g_eax=square+g_ecx;
    sum_flags(square,g_ecx);
    child(FC_ENTRY(fc_guest_sqrt_q16),1,g_eax,0,0);
    g_esi=g_eax;
    uint32_t factor=fc_unit_factor(g_esi);
    if (factor) {
        g_ecx=g_esi>>1;
        g_eax=factor;
        g_edx=0x80000000u%g_ecx;
        logical_flags(0);
        child(FC_ENTRY(fc_guest_scale_xy),2,factor,p,0);
    } else {
        difference_flags(g_esi,1);
    }
    g_eax=g_esi;
    g_ebp=MEM32(sp-4);
    g_esi=MEM32(sp-12);
    g_edi=MEM32(sp-16);
    g_esp=sp+4;
}

static void scale_point(int planar) {
    uint32_t sp=g_esp,p=MEM32(sp+8);
    MEM32(sp-4)=g_ebp;
    FcScale d=fc_scale_point(&spatial_io,p,MEM32(sp+4),planar);
    MEM32(sp+8)=d.last;
    g_eax=d.scaled;
    g_ecx=p;
    g_edx=d.scaled&0xffff0000u;
    logical_flags(g_eax);
    g_esp=sp+4;
}
void fc_guest_scale_xyz(void) { scale_point(0); }
void fc_guest_scale_xy(void) { scale_point(1); }

static void advance(int coarse) {
    uint32_t sp=g_esp,a=MEM32(sp+4),b=MEM32(sp+8),factor=MEM32(sp+12),out=MEM32(sp+16);
    MEM32(sp-4)=coarse?g_ebx:g_ebp;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    FcStep p=fc_step(&spatial_io,a,b,factor,out,coarse);
    g_ecx=p.offset+p.base;
    if (coarse) {
        g_eax=p.base;
        g_edx=a;
        sum_flags(p.offset,p.base);
    } else {
        MEM32(sp+8)=p.direction;
        g_eax=p.offset;
        g_edx=p.offset&0xffff0000u;
        sum_flags(p.base,p.offset);
    }
    g_esp=sp+4;
}
void fc_guest_advance(void) { advance(0); }
void fc_guest_advance_coarse(void) { advance(1); }

void fc_guest_listener(void) {
    uint32_t sp=g_esp,p=MEM32(sp+4),heading=MEM32(sp+12);
    uint32_t out=0x4a1b90u+16*MEM32(sp+16);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_eax=fc_listener_pose(&spatial_io,p,heading,out);
    g_ecx=p-out;
    g_edx=0u-((heading+4096)>>31);
    difference_flags(g_eax+g_edx,g_edx);
    g_esp=sp+4;
}
void fc_guest_listener_count(void) {
    g_eax=MEM32(g_esp+4);
    save_component(0x4a1d10,g_eax);
    g_esp+=4;
}
