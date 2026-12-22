/* Segment queries and actor selection in the PC simulation. */
#include "native_segment.h"
#include "math/native_vector.h"
#include "rewrite_terrain_frame.h"
#include "rewrite_terrain_layout.h"

static inline uint32_t ray_word(uint32_t p) { return terrain_read(p,4); }
static inline uint32_t ray_byte(uint32_t p) { return terrain_read(p,1); }
static inline uint32_t ray_height(uint32_t p) { return (uint32_t)(int8_t)ray_byte(p); }
static inline void ray_store(uint32_t p,uint32_t v) { terrain_write(p,v,4); }

enum {
    RAY_FIRST=0x4a3068,RAY_END=0x4a3ac8,RAY_CONTACT=0x4a3aa8,
    RAY_POINTS=0x4a2fc0,RAY_HIGH=0x4a3178,RAY_WORDS=0x4a3a88,RAY_TYPES=0x4a3040
};
/* Field offsets from the bottom of the 96-byte PC frame. Keep the
 * stack threshold live across adjacent cells and through dispatch. */
enum {
    CHOSEN=16, SIDE=20, REMAINING=24, PLANE_U=28, CEILING=32, FLOOR=36, BEST=40,
    PLANE_T=44, PLANE_V=48, BAND=52, SECTION=56, UPPER=60, THRESHOLD=64,
    RECORD=68, CORNERS=72, CONTACT=76, CLASS=80, SURFACE=84, X_BASE=88, Z_BASE=92,
    START_ARG=100, END_ARG=104, POINT_ARG=108, HEIGHT_ARG=112, MODE_ARG=116
};
#define SLOT(field) MEM32(frame+(field))

static void ray_return(uint32_t frame,uint32_t result) {
    g_eax=result;
    g_edi=SLOT(0);
    g_esi=SLOT(4);
    g_ebp=SLOT(8);
    g_ebx=SLOT(12);
    player_add(frame+16,80);
    g_esp=frame+100;
}

static void ray_publish(uint32_t frame,uint32_t n) {
    uint32_t height=SLOT(HEIGHT_ARG);
    if (height) ray_store(height,ray_word(RAY_HIGH+4*n));
    uint32_t out=SLOT(POINT_ARG);
    if (out) {
        uint32_t at=RAY_POINTS+12*n;
        ray_store(out,ray_word(at+4)+g_edx);
        ray_store(out+4,ray_word(at+8));
        ray_store(out+8,ray_word(at)+g_edi);
    }
    uint32_t channel=(ray_word(RAY_WORDS+4*n)>>13)&3;
    uint32_t material=ray_byte(SLOT(SECTION)+0x370+channel);
    g_edx=ray_word(RAY_TYPES+4*n);
    g_ecx=(material<<8)|g_edx;
    ray_return(frame,g_ecx);
}

static void ray_nearest(uint32_t frame,uint32_t at) {
    /* The axis-only path can inherit the comparison threshold from a
     * previous leaf. Even an unselected diagonal updates this slot. */
    for (;;) {
        uint32_t dz=ray_word(at)-g_ebx;
        uint32_t dx=ray_word(at+4)-g_esi;
        FcRayRange value=fc_ray_distance(dz,dx);
        if (value.rotated) {
            g_esi=ray_word(RAY_FIRST+4);
            g_edx=SLOT(X_BASE);
        }
        if ((int32_t)value.metric<(int32_t)ray_word(frame+THRESHOLD)) {
            ray_store(frame+THRESHOLD,value.metric);
            SLOT(BEST)=SLOT(REMAINING);
        }
        --SLOT(REMAINING);
        SLOT(START_ARG)-=12;
        if (SLOT(REMAINING)>>31) break;
        at=SLOT(START_ARG);
    }
    ray_publish(frame,SLOT(BEST));
}

static void ray_best(uint32_t frame) {
    uint32_t n=SLOT(BEST);
    if (n>>31) ray_return(frame,0);
    else if (!n) ray_publish(frame,n);
    else {
        SLOT(REMAINING)=n;
        SLOT(START_ARG)=RAY_POINTS+12*n;
        ray_nearest(frame,SLOT(START_ARG));
    }
}

typedef enum { CONTINUE_COLUMN, END_COLUMN } FcRayDisposition;

static FcRayDisposition ray_plane_hit(uint32_t frame) {
    uint32_t pos=SLOT(CHOSEN);
    uint32_t height=SLOT(HEIGHT_ARG);
    if (height) ray_store(height,ray_word(pos+8));
    uint32_t out=SLOT(POINT_ARG);
    if (out) {
        ray_store(out,ray_word(pos+4));
        ray_store(out+4,ray_word(pos+8));
        ray_store(out+8,ray_word(pos));
    }
    g_ecx=SLOT(SECTION);
    g_edx=5|(ray_byte(g_ecx+0x370+((SLOT(SURFACE)>>13)&3))<<8);
    ray_return(frame,g_edx);
    return END_COLUMN;
}

static FcRayDisposition ray_plane_test(uint32_t frame) {
    FcZxy basis=fc_plane_basis(g_esi,g_edx,g_ebp,SLOT(PLANE_U),g_ecx,g_ebx);
    SLOT(CLASS)=0u-(g_edi<<8);
    FcZxy a,b;
    b.y=ray_word(RAY_END+8);
    b.z=ray_word(RAY_END);
    a.y=ray_word(RAY_FIRST+8);
    b.x=ray_word(RAY_END+4);
    a.x=ray_word(RAY_FIRST+4);
    g_ebx=a.z=ray_word(RAY_FIRST);
    if (fc_across_plane(a,b,basis,SLOT(BAND),g_edi)) return ray_plane_hit(frame);
    g_edi=SLOT(SIDE);
    g_ecx=basis.z;
    return CONTINUE_COLUMN;
}

static FcRayDisposition ray_plane_shape(uint32_t frame,unsigned shape) {
    switch (shape) {
    case 0:
        g_ecx=0;
        SLOT(PLANE_U)=32;
        break;
    case 1:
        SLOT(PLANE_U)=0;
        g_edi=g_edx;
        g_ebx=0u-32;
        SLOT(BAND)=g_ecx=32;
        break;
    case 2:
        SLOT(PLANE_U)=g_ecx=32;
        break;
    case 3:case 4:
        g_ecx=0;
        SLOT(PLANE_U)=g_ebx=32;
        break;
    default:
        g_ebx=SLOT(PLANE_T);
        g_ecx=SLOT(PLANE_V);
        return ray_plane_test(frame);
    }
    SLOT(PLANE_T)=g_ebx;
    SLOT(PLANE_V)=g_ecx;
    return ray_plane_test(frame);
}

static FcRayDisposition ray_height_span(uint32_t frame) {
    uint32_t from=SLOT(START_ARG),to=SLOT(END_ARG);
    int32_t end=(int32_t)ray_word(to+8)>>8;
    int32_t start=(int32_t)ray_word(from+8)>>8;
    SLOT(CHOSEN)=end<start?from:to;
    int32_t high=end<start?start:end,low=end<start?end:start;
    SLOT(CEILING)=(uint32_t)high;
    g_ecx=low>(int32_t)SLOT(BAND)?(uint32_t)low:SLOT(FLOOR);
    if (low>(int32_t)SLOT(BAND) || high<(int32_t)SLOT(FLOOR)) {
        g_ebx=ray_word(RAY_FIRST);
        return CONTINUE_COLUMN;
    }
    uint32_t shape=ray_byte(0x48c7c8+g_eax)>>3;
    g_edi=g_esi;
    g_ebx=0;
    SLOT(BAND)=0;
    if (shape<=4) FC_SWITCH(0x455c94+shape*4);
    return ray_plane_shape(frame,shape);
}

static FcRayDisposition ray_third_corner(uint32_t frame) {
    if ((int32_t)g_ebp>(int32_t)g_ecx) SLOT(BAND)=g_ebp;
    else if ((int32_t)g_ebp<(int32_t)SLOT(FLOOR)) SLOT(FLOOR)=g_ebp;
    return ray_height_span(frame);
}

static FcRayDisposition ray_plane(uint32_t frame) {
    g_ecx=SLOT(MODE_ARG);
    if (!g_ecx) return CONTINUE_COLUMN;
    uint32_t corners=SLOT(CORNERS),info=0x48c608+4*g_eax;
    uint32_t i=ray_byte(info),k=ray_byte(info+2);
    g_esi=ray_height(corners+i);
    g_edx=ray_height(corners+ray_byte(info+1));
    g_ebp=ray_height(corners+k);
    if ((int32_t)g_edx>(int32_t)g_esi) {
        SLOT(BAND)=g_ecx=g_edx;
        SLOT(FLOOR)=g_esi;
    } else {
        SLOT(BAND)=g_ecx=g_esi;
        SLOT(FLOOR)=g_edx;
    }
    return ray_third_corner(frame);
}

static FcRayDisposition ray_wall_span(uint32_t frame) {
    FcWallSpan span=fc_wall_limits(SLOT(FLOOR),g_ecx,g_esi,g_ebp,g_edi);
    g_ecx=ray_word(g_eax+8);
    if ((int32_t)g_ecx>=(int32_t)span.high || (int32_t)g_ecx<=(int32_t)span.low) return CONTINUE_COLUMN;
    uint32_t n=SLOT(BEST)+1;
    SLOT(UPPER)+=4;
    SLOT(CONTACT)+=12;
    uint32_t point=SLOT(CONTACT);
    ray_store(point,ray_word(g_eax));
    SLOT(BEST)=n;
    ray_store(point+4,ray_word(g_eax+4));
    ray_store(point+8,ray_word(g_eax+8));
    ray_store(RAY_WORDS+4*n,SLOT(SURFACE));
    ray_store(RAY_TYPES+4*n,SLOT(CLASS));
    g_ecx=SLOT(UPPER);
    ray_store(g_ecx,span.high);
    return CONTINUE_COLUMN;
}

static FcRayDisposition ray_contact(uint32_t frame,uint32_t point,uint32_t offset) {
    SLOT(CHOSEN)=g_eax=point;
    SLOT(SIDE)=g_edi=ray_word(point+offset);
    return ray_wall_span(frame);
}

static FcRayDisposition ray_axis(uint32_t frame,unsigned kind) {
    int first=kind==1?!ray_word(RAY_FIRST+4):!g_ebx;
    return ray_contact(frame,first?RAY_FIRST:RAY_END,kind==1?0:4);
}

static FcRayDisposition ray_diagonal(uint32_t frame,unsigned kind) {
    uint32_t z=ray_word(RAY_END);
    if (z==g_ebx) return ray_contact(frame,RAY_FIRST,0);
    uint32_t tail=ray_word(RAY_END+4);
    uint32_t x=ray_word(RAY_FIRST+4);
    uint32_t dz=z-g_ebx,dx=tail-x;
    uint32_t intercept,top,bottom;
    if (kind==3) {
        uint32_t denom=dx+dz;
        SLOT(BAND)=denom;
        if (!denom) {
            g_ecx=x;
            g_edx=dx;
            ray_return(frame,0);
            return END_COLUMN;
        }
        intercept=fc_ray_divide((8192-x)*dz+dx*g_ebx,denom);
        top=ray_word(RAY_END+8);
        ray_store(RAY_CONTACT,intercept);
        ray_store(RAY_CONTACT+4,8192-intercept);
        bottom=ray_word(RAY_FIRST+8);
    } else {
        uint32_t denom=dx-dz;
        if (!denom) {
            g_ecx=0;
            ray_return(frame,0);
            return END_COLUMN;
        }
        g_ebx=ray_word(RAY_FIRST);
        intercept=fc_ray_divide(dx*g_ebx-x*dz,denom);
        top=ray_word(RAY_END+8);
        bottom=ray_word(RAY_FIRST+8);
        ray_store(RAY_CONTACT+4,intercept);
        ray_store(RAY_CONTACT,intercept);
    }
    ray_store(RAY_CONTACT+8,bottom+fc_ray_divide((intercept-g_ebx)*(top-bottom),dz));
    g_ecx=SLOT(CEILING);
    return ray_contact(frame,RAY_CONTACT,0);
}

static FcRayDisposition ray_wall_shape(uint32_t frame,unsigned kind) {
    static const unsigned upper[]={0,12,10,6,8};
    uint32_t band=SLOT(BAND);
    if (band==upper[kind]) {
        g_ebp=g_esi;
        g_esi=g_ecx;
        g_ecx=SLOT(FLOOR);
        if (kind>=3) SLOT(CEILING)=g_ecx;
    } else if (band+1==upper[kind]) {
        if (kind==3) {
            g_ebp=g_ecx;
            SLOT(CEILING)=g_ecx=g_esi;
            g_esi=g_ebp;
        } else g_ebp=g_esi;
    }
    if (kind<3) return ray_axis(frame,kind);
    return ray_diagonal(frame,kind);
}

static FcRayDisposition ray_wall_corners(uint32_t frame) {
    uint32_t p=SLOT(CORNERS),info=0x48c608+4*g_eax;
    SLOT(FLOOR)=ray_height(p+ray_byte(info));
    uint32_t k=ray_byte(info+2);
    uint32_t j=ray_byte(info+1);
    g_esi=ray_height(p+k);
    SLOT(CEILING)=g_ecx=ray_height(p+j);
    g_edx=ray_byte(info+3);
    g_ebp=ray_height(p+g_edx);
    uint32_t kind=SLOT(CLASS);
    if (kind-1>3) {
        g_eax=SLOT(CHOSEN);
        return ray_wall_span(frame);
    }
    FC_SWITCH(0x455cb8+4*(kind-1));
    return ray_wall_shape(frame,kind);
}

static FcRayDisposition ray_filter(uint32_t frame,unsigned kind) {
    if (kind==1) {
        g_ecx=ray_word(RAY_FIRST+4);
        if ((int32_t)g_ecx>0) {
            g_ecx=ray_word(RAY_END+4);
            if ((int32_t)g_ecx>0) return CONTINUE_COLUMN;
        }
    } else if (kind==2) {
        if ((int32_t)g_ebx>0) {
            g_ecx=ray_word(RAY_END);
            if ((int32_t)g_ecx>0) return CONTINUE_COLUMN;
        }
    } else {
        uint32_t z=ray_word(RAY_END);
        uint32_t x=ray_word(RAY_END+4);
        uint32_t start=ray_word(RAY_FIRST+4);
        g_ecx=kind==3?z+x-8192:z-x;
        uint32_t side=kind==3?g_ebx+start-8192:g_ebx-start;
        ray_store(frame+THRESHOLD,g_ecx);
        SLOT(SIDE)=g_edi=side^g_ecx;
        if (g_ecx && (int32_t)g_edi>=0) return CONTINUE_COLUMN;
    }
    return ray_wall_corners(frame);
}

static FcRayDisposition ray_wall(uint32_t frame) {
    uint32_t classifier=ray_byte(0x48c7c8+g_eax),kind=classifier&7;
    SLOT(CLASS)=kind;
    SLOT(BAND)=classifier>>3;
    if (kind-1>3) return ray_wall_corners(frame);
    FC_SWITCH(0x455ca8+4*(kind-1));
    return ray_filter(frame,kind);
}

static void ray_column(uint32_t frame,int advance) {
    for (;;) {
        if (advance && (int32_t)--SLOT(REMAINING)<=0) {
            g_esi=ray_word(RAY_FIRST+4);
            g_edx=SLOT(X_BASE);
            g_edi=SLOT(Z_BASE);
            ray_best(frame);
            return;
        }
        uint32_t word=ray_word(SLOT(RECORD));
        SLOT(RECORD)+=4;
        SLOT(SURFACE)=word;
        g_eax=(word>>15)&127;
        FcRayDisposition result=g_eax>70?ray_wall(frame):ray_plane(frame);
        if (result==END_COLUMN) return;
        advance=1;
    }
}

void fc_guest_tilecross(void) {
    uint32_t frame=g_esp-96;
    SLOT(12)=g_ebx;
    SLOT(8)=g_ebp;
    SLOT(4)=g_esi;
    SLOT(0)=g_edi;
    uint32_t a=SLOT(START_ARG),b=SLOT(END_ARG);
    uint32_t z=ray_word(a);
    uint32_t midz=fc_ray_midpoint(z,ray_word(b));
    SLOT(BEST)=0xffffffff;
    uint32_t x=ray_word(a+4);
    uint32_t midx=fc_ray_midpoint(x,ray_word(b+4));
    uint32_t grid=ray_word(PC_TERRAIN_GRID);
    uint32_t width=ray_word(grid+PC_TERRAIN_WIDTH);
    uint32_t section_row=fc_shift_signed(midx,17),section_col=fc_shift_signed(midz,17);
    uint32_t descriptor=ray_word(grid+pc_terrain_cell_offset(section_row,section_col,width));
    uint32_t sections=ray_word(PC_TERRAIN_SECTIONS);
    uint32_t block=ray_word(sections+pc_terrain_section_offset(descriptor));
    uint32_t row=(midx>>13)&15,tile=row*16+((midz>>13)&15);
    SLOT(SECTION)=block;
    SLOT(Z_BASE)=midz&~8191u;
    SLOT(CORNERS)=block+3*(tile+row+4);
    uint32_t list=terrain_read(block+0x3cc+2*tile,2);
    SLOT(X_BASE)=g_edx=midx&~8191u;
    SLOT(RECORD)=block+0x5d0+(list>>4);
    g_ebx=z-SLOT(Z_BASE);
    ray_store(RAY_FIRST,g_ebx);
    ray_store(RAY_FIRST+4,ray_word(a+4)-g_edx);
    ray_store(RAY_FIRST+8,ray_word(a+8));
    ray_store(RAY_END,ray_word(b)-SLOT(Z_BASE));
    ray_store(RAY_END+4,ray_word(b+4)-g_edx);
    ray_store(RAY_END+8,g_ecx=ray_word(b+8));
    SLOT(REMAINING)=list&15;
    if (!SLOT(REMAINING)) {
        ray_return(frame,0);
        return;
    }
    g_edi=SLOT(SIDE);
    SLOT(UPPER)=RAY_HIGH-4;
    SLOT(CONTACT)=RAY_POINTS-12;
    ray_column(frame,0);
}

#define RAY_CUT(index,code) \
    void fc_guest_resume_tilecross_##index(void) { uint32_t frame=g_esp; code; }
#define RAY_FACE(index,stage) \
    RAY_CUT(index,if ((stage)==CONTINUE_COLUMN) ray_column(frame,1))
RAY_CUT(0,ray_column(frame,0))
RAY_FACE(1,ray_third_corner(frame))
RAY_FACE(2,ray_height_span(frame))
RAY_FACE(3,ray_plane_shape(frame,0))
RAY_FACE(4,ray_plane_shape(frame,1))
RAY_FACE(5,ray_plane_shape(frame,2))
RAY_FACE(6,ray_plane_shape(frame,3))
RAY_FACE(7,ray_plane_test(frame))
RAY_FACE(8,ray_wall(frame))
RAY_FACE(9,ray_filter(frame,1))
RAY_FACE(10,ray_filter(frame,2))
RAY_FACE(11,ray_filter(frame,3))
RAY_FACE(12,ray_filter(frame,4))
RAY_FACE(13,ray_wall_corners(frame))
RAY_FACE(14,ray_wall_shape(frame,1))
RAY_FACE(15,ray_axis(frame,1))
RAY_FACE(16,ray_wall_shape(frame,2))
RAY_FACE(17,ray_axis(frame,2))
RAY_FACE(18,ray_wall_shape(frame,3))
RAY_FACE(19,ray_diagonal(frame,3))
RAY_FACE(20,ray_wall_shape(frame,4))
RAY_FACE(21,ray_diagonal(frame,4))
RAY_FACE(22,ray_wall_span(frame))
RAY_CUT(23,ray_column(frame,1))
RAY_CUT(24,ray_nearest(frame,SLOT(START_ARG)))
RAY_CUT(25,ray_nearest(frame,g_eax))
#undef RAY_FACE
#undef RAY_CUT
#undef SLOT

/* Work in the absolute major direction. A and B here mean the major
 * and minor coordinates. The two axes have independent crossing
 * sequences. A tie consumes the A crossing first. */
enum {
    A_START=-4, A_INCREMENT=-8, A_MINOR=-12, A_END=-16,
    Y_START=-20, B_INCREMENT=-24, Y_MAJOR_STEP=-28, B_END=-32,
    AXES=-36, A_MAJOR=-40, FRACTION=-44, B_STEP=-48, Y_END=-52,
    TEMPORARY=-56, Y_MAJOR=-60, B_MAJOR=-64,
    LAST_Y=-68, LAST_X=-72, LAST_Z=-76,
    FIRST_Y=-80, FIRST_X=-84, FIRST_Z=-88,
    Y_DELTA=8, B_MINOR=12, HIT_POINT=16, HIT_HEIGHT=20, QUERY_MODE=24
};
enum { CELL_STEP=1<<18,NO_CROSSING=1<<30 };
#define W(field) MEM32(g_ebp+(field))

static void grid_finish(void) {
    g_edi=W(-100);
    g_esi=W(-96);
    g_ebx=W(-92);
    g_esp=g_ebp+8;
    g_ebp=W(0);
}

static uint32_t grid_round(uint32_t v) {
    return fc_shift_signed(v+16,5);
}

static void grid_step(int last) {
    if (W(A_START)) {
        W(LAST_Z)=0u-W(LAST_Z);
        W(LAST_X)=0u-W(LAST_X);
    }
    if (W(TEMPORARY)) {
        uint32_t z=W(LAST_X);
        W(LAST_X)=W(LAST_Z);
        W(LAST_Z)=z;
        player_test(z);
    } else player_test(0);
    uint32_t at=g_ebp-124;
    g_edx=W(HIT_POINT);
    g_eax=g_ebp+LAST_Z;
    g_ecx=g_ebp+FIRST_Z;
    MEM32(at+20)=W(QUERY_MODE);
    MEM32(at+16)=W(HIT_HEIGHT);
    MEM32(at+12)=g_edx;
    MEM32(at+8)=g_eax;
    MEM32(at+4)=g_ecx;
    terrain_call(last?0x455467:0x4553e7,FC_ENTRY(fc_guest_tilecross),at,5);
}

static void grid_walk(int pending) {
    for (;;) {
        if (!pending) {
            g_esi=W(A_END);
            W(FIRST_X)=g_eax;
            W(FIRST_Z)=g_ecx;
            W(FIRST_Y)=g_edx;
            if ((int32_t)g_edi>=(int32_t)g_esi && (int32_t)W(A_MINOR)>=(int32_t)g_esi) {
                W(LAST_Y)=grid_round(W(Y_END));
                W(LAST_Z)=grid_round(g_esi);
                W(LAST_X)=grid_round(W(B_END));
                grid_step(1);
                break;
            }
            if ((int32_t)g_edi<=(int32_t)W(A_MINOR)) {
                W(LAST_Y)=fc_shift_signed(W(AXES),5);
                W(LAST_Z)=fc_shift_signed(W(A_MAJOR),5);
                W(LAST_X)=fc_shift_signed(W(FRACTION),5);
                g_edi+=CELL_STEP;
                W(A_MAJOR)+=CELL_STEP;
                W(FRACTION)+=W(B_INCREMENT);
                W(AXES)+=W(Y_MAJOR_STEP);
                g_esi=W(AXES);
            } else {
                W(LAST_Y)=fc_shift_signed(W(Y_START),5);
                W(LAST_Z)=fc_shift_signed(W(B_MINOR),5);
                W(LAST_X)=fc_shift_signed(g_ebx,5);
                g_ebx+=W(B_STEP);
                W(A_MINOR)+=W(A_INCREMENT);
                W(B_MINOR)+=W(A_INCREMENT);
                W(Y_START)+=W(Y_DELTA);
                g_esi=W(Y_START);
            }
        }
        pending=0;
        grid_step(0);
        player_test(g_eax);
        if (g_eax) break;
        g_edx=W(LAST_Y);
        g_eax=W(LAST_X);
        g_ecx=W(LAST_Z);
    }
    grid_finish();
}

static void grid_begin(void) {
    uint32_t a=grid_round(W(A_START)),b=grid_round(g_edi);
    g_edx=grid_round(W(Y_START));
    uint32_t flags=W(AXES);
    W(A_START)=flags&2;
    W(TEMPORARY)=flags&1;
    if (flags&2) {
        a=0u-a;
        b=0u-b;
    }
    g_ecx=flags&1?b:a;
    g_eax=flags&1?a:b;
    W(B_INCREMENT)=fc_shift_signed(W(B_INCREMENT),3);
    W(A_INCREMENT)=fc_shift_signed(W(A_INCREMENT),3);
    W(Y_MAJOR_STEP)=fc_shift_signed(W(Y_MAJOR_STEP),3);
    W(Y_DELTA)=fc_shift_signed(W(Y_DELTA),3);
    W(AXES)=W(Y_MAJOR)+16;
    W(Y_START)=g_ebx+16;
    g_edi=W(A_MAJOR);
    W(A_MAJOR)+=16;
    g_ebx=W(B_MINOR)+16;
    W(B_MINOR)=W(A_MINOR)+16;
    W(FRACTION)=W(B_MAJOR)+16;
    grid_walk(0);
}

static void grid_single_y(int reverse) {
    W(FRACTION)=g_eax;
    W(B_STEP)=reverse?0u-CELL_STEP:CELL_STEP;
    g_ebx=W(Y_START)+fc_fixed_product(g_eax,W(Y_DELTA));
    grid_begin();
}

static void grid_single_a(int reverse) {
    W(FRACTION)=g_eax;
    W(A_MINOR)=W(A_START)+fc_fixed_product(g_eax,W(A_MINOR));
    g_eax=fc_ray_fraction(g_ebx,g_ecx);
    grid_single_y(reverse);
}

static void grid_many_y(int reverse) {
    W(TEMPORARY)=g_esi;
    uint32_t delta=fc_ray_offset(W(Y_DELTA),g_esi);
    W(B_STEP)=reverse?0u-CELL_STEP:CELL_STEP;
    g_ebx=W(Y_START)+(reverse?0u-delta:delta);
    grid_begin();
}

static void grid_many_a(int reverse) {
    g_esi=W(B_MINOR)-g_edi;
    uint32_t delta=fc_ray_offset(W(A_INCREMENT),g_esi);
    W(A_MINOR)=W(A_START)+(reverse?0u-delta:delta);
    W(Y_DELTA)=fc_ray_slope(g_ebx,reverse?0u-g_ecx:g_ecx);
    grid_many_y(reverse);
}

static void grid_minor(void) {
    uint32_t crossings=fc_shift_signed(W(B_END),18)-fc_shift_signed(g_edi,18);
    if (!crossings) {
        g_ebx=W(QUERY_MODE);
        W(A_MINOR)=NO_CROSSING;
        grid_begin();
        return;
    }
    int reverse=crossings>>31;
    W(B_MINOR)=(g_edi&~(CELL_STEP-1u))+(reverse?0:CELL_STEP);
    if (crossings==1 || crossings==0xffffffffu) {
        W(A_INCREMENT)=NO_CROSSING;
        g_ebx=W(B_MINOR)-g_edi;
        g_eax=fc_ray_fraction(g_ebx,g_ecx);
        grid_single_a(reverse);
    } else {
        uint32_t span=reverse?0u-g_ecx:g_ecx;
        if (reverse) W(FRACTION)=span;
        W(A_INCREMENT)=fc_ray_slope(g_esi,span);
        grid_many_a(reverse);
    }
}

static void grid_major_y(void) {
    W(B_MINOR)=W(B_STEP);
    W(Y_MAJOR)=W(Y_START)+fc_ray_offset(W(Y_MAJOR_STEP),W(B_MINOR));
    grid_minor();
}

static void grid_major_b(void) {
    W(B_INCREMENT)=g_eax;
    W(B_STEP)=W(A_MAJOR)-W(A_START);
    W(B_MAJOR)=g_edi+fc_ray_offset(g_eax,W(B_STEP));
    g_ebx=W(Y_DELTA);
    W(Y_MAJOR_STEP)=fc_ray_slope(g_ebx,g_esi);
    grid_major_y();
}

void fc_guest_gridwalk(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    W(-92)=g_ebx;
    W(-96)=g_esi;
    W(-100)=g_edi;
    uint32_t a=W(8),b=W(12);
    uint32_t x0=ray_word(a)<<5;
    uint32_t y0=ray_word(a+4)<<5;
    g_edx=ray_word(a+8)<<5;
    W(Y_END)=ray_word(b+4)<<5;
    g_ecx=ray_word(b)<<5;
    W(A_END)=ray_word(b+8)<<5;
    uint32_t z_limit=(ray_word(ray_word(PC_TERRAIN_GRID)+PC_TERRAIN_WIDTH)-1)<<22;
    W(AXES)=0;
    W(A_START)=g_edx;
    W(Y_START)=y0;
    W(B_END)=g_ecx;
    if ((int32_t)g_edx<0 || (int32_t)g_edx>=(int32_t)z_limit ||
        (int32_t)W(A_END)<0 || (int32_t)W(A_END)>=(int32_t)z_limit) goto outside;
    uint32_t x_limit=(ray_word(ray_word(PC_TERRAIN_GRID)+PC_TERRAIN_HEIGHT)-1)<<22;
    if ((int32_t)x0<0 || (int32_t)x0>=(int32_t)x_limit ||
        (int32_t)g_ecx<0 || (int32_t)g_ecx>=(int32_t)x_limit) goto outside;
    FcRayAxes axes=fc_ray_axes(g_edx,x0,W(A_END),g_ecx);
    W(AXES)=axes.flags;
    W(A_START)=axes.first_major;
    W(A_END)=axes.end_major;
    W(B_END)=axes.end_minor;
    g_edi=axes.first_minor;
    W(A_MINOR)=g_esi=axes.major;
    W(B_MINOR)=g_ecx=axes.minor;
    W(Y_DELTA)=g_ebx=W(Y_END)-y0;
    if ((axes.first_major>>18)==(axes.end_major>>18)) {
        W(A_MAJOR)=NO_CROSSING;
        grid_minor();
    } else {
        W(A_MAJOR)=(axes.first_major&~(CELL_STEP-1u))+CELL_STEP;
        g_eax=fc_ray_slope(g_ecx,g_esi);
        grid_major_b();
    }
    return;
outside:
    g_eax=0;
    player_test(0);
    grid_finish();
}

#define GRID_CUT(n,stage) void fc_guest_resume_gridwalk_##n(void) { stage; }
GRID_CUT(0,grid_major_b())
GRID_CUT(1,W(Y_MAJOR_STEP)=g_eax; grid_major_y())
GRID_CUT(2,grid_major_y())
GRID_CUT(3,grid_minor())
GRID_CUT(4,grid_many_a(0))
GRID_CUT(5,grid_many_y(0))
GRID_CUT(6,grid_single_a(0))
GRID_CUT(7,grid_single_y(0))
GRID_CUT(8,grid_many_a(1))
GRID_CUT(9,grid_many_y(1))
GRID_CUT(10,grid_single_a(1))
GRID_CUT(11,grid_single_y(1))
GRID_CUT(12,grid_begin())
GRID_CUT(13,grid_walk(0))
GRID_CUT(14,grid_walk(1))
#undef GRID_CUT
#undef W

#include "gameplay/actors/native_actor_selection.h"
#include "gameplay/actors/rewrite_actor_layout.h"

/* The selector first scans active actors. Random mode then walks
 * the list again using just the ID and field tests. Keep the two
 * populations separate, as the second pass can choose an actor
 * the first pass skipped. */
enum {
    POINTER=16, POPULATION=20, LIMIT=24, INDEX=28, WINNER=32, IDENTITY=36,
    SOURCE=44, BEST_PRIORITY=SOURCE, FIELD=48, VALUE=52, MODE=56, RANGE=60, CUTOFF=64, PRIORITY=68
};
#define PICK(field) MEM32(frame+(field))

static void actor_result(uint32_t frame,uint32_t actor) {
    g_eax=actor;
    g_edi=PICK(0);
    g_esi=PICK(4);
    g_ebp=PICK(8);
    g_ebx=PICK(12);
    player_add(frame+16,24);
    g_esp=frame+44;
}

static int actor_match(uint32_t object,uint32_t selector,uint32_t value,int rescan) {
    uint32_t field;
    switch (selector) {
    case 1:field=ray_byte(object+PC_ACTOR_CLASS);break;
    case 2:field=terrain_read(object+PC_ACTOR_NUMBER,2);break;
    case 3:field=ray_byte(object+PC_ACTOR_GROUP);break;
    case 4:field=ray_byte(object+PC_ACTOR_TEAM);break;
    case 5:
        field=ray_byte(object+PC_ACTOR_TEAM);
        g_ecx=rescan?value:fc_frame_low8(g_ecx,field);
        return fc_actor_mask(field,value);
    case 7:return (ray_byte(object+PC_ACTOR_NUMBER+1)&0x40)!=0;
    default:return rescan;
    }
    if (rescan || selector==1 || selector==4) g_ecx=field;
    return field==value;
}

typedef enum { CHECK_ID, CHECK_FIELD, TAKE_ORDINAL, NEXT_ACTOR } RescanStage;
static void actor_rescan(uint32_t frame,RescanStage stage,uint32_t selector) {
    for (;;) {
        if (stage==CHECK_ID) {
            g_eax=ray_word(g_esi);
            g_ecx=ray_word(g_eax+PC_ACTOR_ID);
            if (fc_active_identity(g_ecx) && g_ecx!=PICK(IDENTITY)) {
                selector=PICK(FIELD);
                g_ecx=selector-1;
                stage=TAKE_ORDINAL;
                if (g_ecx<=6) {
                    FC_SWITCH(0x43bee4+4*g_ecx);
                    stage=CHECK_FIELD;
                }
            } else stage=NEXT_ACTOR;
        }
        if (stage==CHECK_FIELD)
            stage=actor_match(g_eax,selector,PICK(VALUE),1)?TAKE_ORDINAL:NEXT_ACTOR;
        if (stage==TAKE_ORDINAL && (int32_t)--g_edx<0) {
            actor_result(frame,g_eax);
            return;
        }
        ++g_edi;
        g_esi+=4;
        if ((int32_t)g_edi>=(int32_t)g_ebp) break;
        stage=CHECK_ID;
    }
    actor_result(frame,0);
}

static void actor_complete(uint32_t frame) {
    if (g_edx!=FC_SEARCH_RANDOM) {
        actor_result(frame,PICK(WINNER));
        return;
    }
    g_esi=PICK(POPULATION);
    if ((int32_t)g_esi<=0) {
        actor_result(frame,0);
        return;
    }
    player_test(g_esi);
    terrain_call(0x43bdfe,FC_ENTRY(fc_guest_rng_draw_primary),frame-4,0);
    g_ebp=ray_word(PC_ACTIVE_COUNT);
    FcSearchDraw draw=fc_search_draw(g_eax,g_esi,(int32_t)g_ebp);
    g_edx=draw.ordinal;
    g_edi=0;
    if (!draw.rescan) actor_result(frame,0);
    else {
        g_esi=PC_ACTIVE_SLOTS;
        actor_rescan(frame,CHECK_ID,0);
    }
}

static int actor_passes_rank(uint32_t frame,enum FcSearchRankTest test) {
    g_ecx=fc_search_rank(ray_byte(g_esi+PC_ACTOR_DAMAGE_KIND));
    return fc_search_rank_passes(test,g_ecx,(int32_t)PICK(BEST_PRIORITY));
}

static void actor_measure(uint32_t frame) {
    /* Each candidate gets the original range, even after finding a winner. */
    g_edx=PICK(CUTOFF);
    g_eax=PICK(RANGE);
    MEM32(frame-4)=g_edx;
    MEM32(frame-8)=g_eax;
    MEM32(frame-12)=g_esi;
    MEM32(frame-16)=g_ebp;
    terrain_call(0x43bd4a,FC_ENTRY(fc_guest_lock_range),frame-20,4);
    g_edi=g_eax;
    g_edx=PICK(MODE);
}

static int actor_visible(uint32_t frame) {
    player_sub(g_edx,FC_SEARCH_RANGE);
    g_edx=g_esi+PC_ACTOR_BOUND_CENTER;
    g_eax=g_ebp+PC_ACTOR_BOUND_CENTER;
    MEM32(frame-4)=0;
    MEM32(frame-8)=0;
    MEM32(frame-12)=0;
    MEM32(frame-16)=g_edx;
    MEM32(frame-20)=g_eax;
    terrain_call(0x43bd89,FC_ENTRY(fc_guest_gridwalk),frame-24,5);
    g_edx=PICK(MODE);
    return !g_eax;
}

static void actor_evaluate(uint32_t frame) {
    uint32_t priority=MEM8(frame+PRIORITY);
    if (priority) {
        if (!actor_passes_rank(frame,FC_SEARCH_BEFORE_RANGE)) return;
        player_sub(g_ecx,PICK(BEST_PRIORITY));
    } else player_flags(FK_NARROW(FK_TEST,24),0,0,0);

    actor_measure(frame);
    if ((int32_t)g_edi<0) return;
    if ((int32_t)g_edi>=(int32_t)PICK(LIMIT)) {
        if (!priority || !actor_passes_rank(frame,FC_SEARCH_NOT_CLOSER)) return;
    }
    if (g_edx!=FC_SEARCH_RANGE && !actor_visible(frame)) return;

    /* Read the winning priority again after the last child call. */
    PICK(LIMIT)=g_edi;
    PICK(WINNER)=g_esi;
    if (priority) PICK(BEST_PRIORITY)=fc_search_rank(ray_byte(g_esi+PC_ACTOR_DAMAGE_KIND));
}

static int actor_eligible(uint32_t frame) {
    g_esi=ray_word(PICK(POINTER));
    uint32_t key=ray_word(g_esi+PC_ACTOR_ID);
    if (!fc_active_identity(key) || key==PICK(IDENTITY) || g_esi==g_ebp) return 0;
    enum FcSearchAccess access=fc_search_access(ray_word(g_esi+PC_ACTOR_FLAGS));
    if (access==FC_SEARCH_BLOCKED) return 0;
    return ray_byte(g_ebp+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER || access==FC_SEARCH_OPEN;
}

typedef enum { FILTER_ACTOR, MATCH_ACTOR, DECIDE_MODE, SCORE_ACTOR, COUNT_ACTOR, ADVANCE_ACTOR } PickStage;
static void actor_scan(uint32_t frame,PickStage stage,uint32_t selector) {
    for (;;) {
        if (stage==FILTER_ACTOR) {
            if (actor_eligible(frame)) {
                selector=g_ecx=PICK(FIELD);
                if (selector-1>6) {
                    actor_result(frame,0);
                    return;
                }
                FC_SWITCH(0x43beb8+4*(selector-1));
                if (selector==6) {
                    actor_result(frame,0);
                    return;
                }
                stage=MATCH_ACTOR;
            } else stage=ADVANCE_ACTOR;
        }
        if (stage==MATCH_ACTOR)
            stage=actor_match(g_esi,selector,g_ebx,0)?DECIDE_MODE:ADVANCE_ACTOR;
        if (stage==DECIDE_MODE) {
            enum FcSearchAction action=fc_search_match(g_edx);
            if (action==FC_SEARCH_ABORT) {
                actor_result(frame,0);
                return;
            }
            FC_SWITCH(0x43bed4+4*g_edx);
            if (action==FC_SEARCH_TAKE) {
                actor_result(frame,g_esi);
                return;
            }
            stage=action==FC_SEARCH_COUNT?COUNT_ACTOR:SCORE_ACTOR;
        }
        if (stage==SCORE_ACTOR) actor_evaluate(frame);
        if (stage==COUNT_ACTOR) ++PICK(POPULATION);
        g_ecx=ray_word(PC_ACTIVE_COUNT);
        g_eax=++PICK(INDEX);
        PICK(POINTER)+=4;
        if ((int32_t)g_eax>=(int32_t)g_ecx) break;
        stage=FILTER_ACTOR;
    }
    actor_complete(frame);
}

void fc_guest_selectactor(void) {
    uint32_t frame=g_esp-40;
    PICK(12)=g_ebx;
    PICK(8)=g_ebp;
    PICK(4)=g_esi;
    PICK(0)=g_edi;
    g_edx=PICK(MODE);
    if (g_edx==FC_SEARCH_SELF) {
        actor_result(frame,PICK(SOURCE));
        return;
    }
    g_ebp=PICK(SOURCE);
    PICK(POPULATION)=0;
    PICK(WINNER)=0;
    PICK(IDENTITY)=ray_word(g_ebp+PC_ACTOR_ID);
    PICK(LIMIT)=PICK(RANGE);
    /* EBP keeps the actor. Its original argument becomes signed priority -1. */
    if (MEM8(frame+PRIORITY)) PICK(BEST_PRIORITY)=UINT32_MAX;
    g_ecx=ray_word(PC_ACTIVE_COUNT);
    g_ebx=PICK(VALUE);
    PICK(INDEX)=0;
    if ((int32_t)g_ecx>0) {
        PICK(POINTER)=PC_ACTIVE_SLOTS;
        actor_scan(frame,FILTER_ACTOR,0);
    } else actor_complete(frame);
}

#define ACTOR_CUT(n,call) void fc_guest_resume_selectactor_##n(void) { call; }
ACTOR_CUT(0,actor_scan(g_esp,FILTER_ACTOR,0))
ACTOR_CUT(1,actor_scan(g_esp,MATCH_ACTOR,2))
ACTOR_CUT(2,actor_scan(g_esp,MATCH_ACTOR,1))
ACTOR_CUT(3,actor_scan(g_esp,MATCH_ACTOR,3))
ACTOR_CUT(4,actor_scan(g_esp,MATCH_ACTOR,4))
ACTOR_CUT(5,actor_scan(g_esp,MATCH_ACTOR,5))
ACTOR_CUT(6,actor_scan(g_esp,MATCH_ACTOR,7))
ACTOR_CUT(7,actor_scan(g_esp,DECIDE_MODE,0))
ACTOR_CUT(8,actor_scan(g_esp,SCORE_ACTOR,0))
ACTOR_CUT(9,actor_scan(g_esp,ADVANCE_ACTOR,0))
ACTOR_CUT(10,actor_result(g_esp,g_esi))
ACTOR_CUT(11,actor_complete(g_esp))
ACTOR_CUT(12,actor_rescan(g_esp,CHECK_ID,0))
ACTOR_CUT(13,actor_rescan(g_esp,CHECK_FIELD,2))
ACTOR_CUT(14,actor_rescan(g_esp,CHECK_FIELD,1))
ACTOR_CUT(15,actor_rescan(g_esp,CHECK_FIELD,3))
ACTOR_CUT(16,actor_rescan(g_esp,CHECK_FIELD,4))
ACTOR_CUT(17,actor_rescan(g_esp,CHECK_FIELD,5))
ACTOR_CUT(18,actor_rescan(g_esp,CHECK_FIELD,7))
ACTOR_CUT(19,actor_rescan(g_esp,TAKE_ORDINAL,0))
ACTOR_CUT(20,actor_rescan(g_esp,NEXT_ACTOR,0))
ACTOR_CUT(21,actor_result(g_esp,0))
ACTOR_CUT(22,actor_scan(g_esp,COUNT_ACTOR,0))
#undef ACTOR_CUT
#undef PICK
