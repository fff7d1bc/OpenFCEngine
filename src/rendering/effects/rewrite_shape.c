/* Bind procedural surfaces to the PC point, packet and transform pools. */
#include "native_shape.h"
#include "rendering/rewrite_draw_layout.h"
#include "rewrite_dome_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "math/native_vector.h"
#include "core/abi/rewrite_mesh_frame.h"

static void dome_face(uint32_t p,FcDomeFace face) {
    mesh_store8(p,face.count);
    for (unsigned i=0;i<face.count;++i) mesh_store8(p+1+i,face.vertex[i]);
}

void fc_guest_domerow(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    int columns=(int16_t)MEM16(sp+8);
    uint32_t faces=MEM32(sp+4);
    for (int i=1;i<columns;++i,faces+=5)
        dome_face(faces,fc_dome_face(0,i,1));
    uint32_t upper=1,lower=(uint32_t)columns+1;
    g_eax=(uint32_t)(int16_t)MEM16(sp+16);
    while ((int32_t)lower<(int32_t)g_eax) {
        for (int i=1;i<columns;++i,faces+=5)
            dome_face(faces,fc_dome_face(upper++,lower++,0));
        ++upper;
        ++lower;
        g_eax=(uint32_t)(int16_t)MEM16(sp+16);
    }
    player_sub(g_ecx=lower,g_eax);
    g_edx=upper;
    fc_frame_return(sp);
}

void fc_guest_domepoint(void) {
    uint32_t sp=g_esp;
    g_eax=(uint32_t)(int16_t)MEM16(sp+12);
    g_ecx=(uint32_t)(int16_t)MEM16(sp+20)*g_eax;
    player_test(g_eax);
    g_edx=0;
    if ((int32_t)g_eax>0) {
        g_eax=MEM32(sp+16);
        MEM32(sp-4)=g_edi;
        MEM32(sp-8)=g_esi;
        MEM32(sp-12)=g_ebp;
        MEM32(sp-16)=g_ebx;
        g_ecx=MEM32(sp+4)+8*g_ecx+4;
        uint32_t source=MEM32(sp+8);
        do {
            uint32_t p=source+8*g_edx;
            uint32_t target=g_ecx-4;
            /* The two signed selectors can flip the cross section.
             * Each vertex occupies eight bytes, including a spare word. */
            for (unsigned axis=0;axis<3;++axis) {
                uint32_t lane=axis==1?1:mesh_i8(g_eax+6+(axis==2));
                uint32_t v=mesh_i16(p+2*lane);
                uint32_t scale=mesh_i16(g_eax+2*axis);
                mesh_store16(target+2*axis,fc_dome_component(v,scale));
            }
            g_ecx+=8;
            player_sub(++g_edx,(uint32_t)(int16_t)MEM16(sp+12));
        } while ((int32_t)g_edx<(int16_t)MEM16(sp+12));
    }
    g_esp=sp+4;
}

static void anchor_transform(uint32_t sp,uint32_t site,uint32_t in,uint32_t out,unsigned count) {
    MEM32(sp-20)=count;
    MEM32(sp-24)=out;
    MEM32(sp-28)=in;
    MEM32(sp-32)=g_ebp;
    mesh_call(site,FC_ENTRY(fc_guest_transform_many),sp-36,4);
}

void fc_guest_effectanchor(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    g_eax=MEM32(sp+8);
    g_esi=MEM32(sp+4);
    player_flags(FK_NARROW(FK_TEST,24),(g_eax&0xff00u)<<16,1u<<24,0);
    if (!g_esi && (g_eax&0x100)) player_test(g_esi=MEM32(sp+20));
    if (!(g_eax&0x100) || !g_esi) {
        g_eax=MEM32(sp+24);
        fc_frame_return(sp);
        return;
    }
    /* Attach the effect's offset to the active parent basis. The
     * scratch transform can retain the previous orientation. */
    g_edi=MEM32(sp+24);
    g_ebp=g_esi+4;
    g_ebx=g_edi+0x24;
    anchor_transform(sp,0x42c7f5,g_ebx,0x4a13b4,1);
    g_eax=mesh_word(g_esi+0x28);
    g_eax+=mesh_word(g_ebx);
    mesh_store(0x4a13b4,g_eax);
    g_ecx=mesh_word(g_esi+0x2c);
    g_ecx+=mesh_word(g_edi+0x28);
    g_eax=fc_frame_low8(g_eax,MEM8(sp+16));
    mesh_store(0x4a13b8,g_ecx);
    g_edx=mesh_word(g_esi+0x30);
    g_edx+=mesh_word(g_edi+0x2c);
    player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
    mesh_store(0x4a13bc,g_edx);
    if ((uint8_t)g_eax) anchor_transform(sp,0x42c834,g_edi,0x4a1390,3);
    g_eax=0x4a1390;
    fc_frame_return(sp);
}

static inline void mesh_compare16(uint32_t a,uint32_t b) {
    a<<=16;
    b<<=16;
    player_flags(FK_NARROW(FK_CMP,16),a,b,a<b);
}

static void ring_header(uint32_t effect) {
    mesh_store16(effect+0x72,0);
    mesh_store16(effect+0x76,20);
    mesh_store16(effect+0x74,5);
}

void fc_guest_ringinit(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=1;
    MEM32(sp-16)=160;
    mesh_call(0x4196e9,FC_ENTRY(fc_guest_poolalloc),sp-20,2);
    if (!g_eax) {
        player_test(0);
        g_esp=sp+4;
        return;
    }
    MEM32(sp-12)=g_edi;
    uint32_t p=g_esi=g_eax,q=g_edi=MEM32(sp+4);
    g_ebx=0;
    int requested=(int32_t)mesh_i16(q+0x40);
    int snapped=fc_ring_divisions(requested);
    if (snapped!=requested) mesh_store16(q+0x40,(uint32_t)snapped);
    uint32_t divisions=mesh_half(q+0x40);
    mesh_compare16(divisions,8);
    if ((int16_t)divisions<8) mesh_store16(q+0x40,8);

    mesh_store16(p+0x6a,mesh_half(q+0x36));
    mesh_store16(p+0x68,mesh_half(q+0x34));
    mesh_store16(p+0x64,mesh_half(q+0x40));
    ring_header(p);
    mesh_store16(p+0x6c,0);
    mesh_store16(p+0x70,mesh_half(q+0x3a));
    mesh_store16(p+0x6e,mesh_half(q+0x38));
    mesh_store16(p+0x98,mesh_half(q+0x52));
    for (unsigned i=0;i<6;++i) mesh_store8(p+0x89+i+(i>=3),mesh_byte(q+0x42+i));
    g_edx=fc_frame_low16(requested<0 && requested==snapped?~0u:0,mesh_half(q+0x48));
    mesh_store16(p+0x86,g_edx);
    mesh_store8(p+0x8c,mesh_byte(q+0x4a));
    ring_header(p);
    static const uint16_t profile[]={0,226,0,226,32,25,5};
    for (unsigned i=0;i<7;++i) mesh_store16(p+0x78+2*i,profile[i]);
    g_ecx=226;
    g_eax=5;
    MEM32(sp-16)=q;
    MEM32(sp-20)=p;
    mesh_call(0x41980a,FC_ENTRY(fc_guest_effectinit),sp-24,2);

    mesh_store(p+0x24,0x419880);
    mesh_store16(p+0x90,mesh_half(q+0x3c));
    mesh_store16(p+0x92,mesh_half(q+0x3e));
    mesh_store16(p+0x94,mesh_half(q+0x4e));
    g_edx=fc_frame_low16(g_edx,mesh_half(q+0x50));
    g_ecx=fc_frame_low16(g_ecx,mesh_half(p+0x64));
    mesh_store16(p+0x96,g_edx);
    mesh_store16(p+0x12,mesh_half(q+0x4c));
    uint32_t flags=mesh_half(p+0x98);
    if (flags&16) g_ecx*=2;
    player_flags(FK_NARROW(FK_TEST,24),flags<<24,1u<<24,0);
    mesh_store16(p+8,flags&1?0:g_ecx);
    mesh_store16(p+10,flags&1?g_ecx:0);
    g_eax=p;
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_ringattach(void) {
    uint32_t sp=g_esp,p=g_ecx=MEM32(sp+4);
    uint32_t current=mesh_half(p+0x86);
    mesh_compare16(current,16);
    if ((int16_t)current<16) {
        mesh_store16(p+0x86,0);
    } else {
        MEM32(sp-4)=g_edi;
        MEM32(sp-8)=g_esi;
        uint32_t peak=0;
        for (unsigned i=0;i<6;++i) {
            uint32_t channel=mesh_byte(p+0x89+i+(i>=3));
            if (channel>peak) peak=channel;
        }
        uint32_t duration=mesh_i16(mesh_word(p+0x20)+0x48);
        FcRingFade fade=fc_ring_fade(duration,peak);
        g_edx=fade.remainder;
        player_shift(g_eax=fade.attenuation,fade.carry);
        mesh_store16(p+0x86,g_eax);
    }
    g_esp=sp+4;
}

static uint32_t ring_owner(uint32_t linked) {
    if (!linked || mesh_byte(linked+0x38)) return 0;
    return mesh_word(linked+4);
}

static void ring_sweep(uint32_t sp) {
    g_edi=g_eax;
    unsigned diagonal=mesh_byte(g_esi+0x99);
    player_flags(FK_NARROW(FK_TEST,24),diagonal<<24,2u<<24,0);
    if (diagonal&2) {
        g_eax=sp+4;
        g_ecx=sp-4;
    } else {
        g_edx=sp+4;
        g_eax=sp-4;
    }
    MEM32(sp-16)=sp+4;
    MEM32(sp-20)=sp-4;
    MEM32(sp-24)=diagonal&2?256:512;
    mesh_call(0x418bb6,FC_ENTRY(fc_guest_sincos),sp-28,3);

    uint32_t owner=ring_owner(mesh_word(g_esi+0x1c));
    uint32_t flags=mesh_byte(g_esi+0x98);
    uint32_t width=mesh_i16(g_esi+0x70);
    uint32_t distance=mesh_i16(g_esi+0x12);
    MEM32(sp-16)=owner;
    MEM32(sp-20)=MEM32(sp+4);
    g_edx=g_edi+0x18;
    MEM32(sp-24)=g_edx;
    MEM32(sp-28)=distance<<4;
    g_eax=mesh_word(g_esi+0x20);
    g_edi+=0x24;
    MEM32(sp-32)=fc_ring_outer(distance,width,flags);
    player_test(0);
    g_ecx=mesh_half(g_eax+0x2e);
    MEM32(sp-36)=g_ecx;
    MEM32(sp-40)=g_edi;
    mesh_call(0x418c0c,FC_ENTRY(fc_guest_areacone),sp-44,7);
}

static void ring_overlap(uint32_t sp) {
    g_ecx=fc_frame_low8(g_ecx,mesh_byte(g_esi+0x10));
    if (g_ecx&8) g_edi=mesh_word(0x511fd0);
    else if (g_ecx&16) g_edi=mesh_word(0x511fd4);
    else {
        g_ecx=mesh_word(g_esi+0x1c);
        g_edi=ring_owner(g_ecx);
    }
    g_ecx=fc_frame_low16(g_ecx,mesh_half(g_esi+0x98));
    uint32_t width=mesh_i16(g_esi+0x70);
    g_ebx=mesh_i16(g_esi+0x12);
    uint32_t radius=fc_ring_outer(g_ebx,width,g_ecx);
    g_eax+=0x24;
    MEM32(sp-20)=fc_frame_low8(g_ecx,(g_ecx>>5)&2);
    MEM32(sp-24)=g_edi;
    MEM32(sp-28)=mesh_i16(g_esi+0x9a)<<4;
    MEM32(sp-32)=radius;
    g_edx=mesh_word(g_esi+0x20);
    player_test(0);
    g_ecx=mesh_half(g_edx+0x2e);
    MEM32(sp-36)=g_ecx;
    MEM32(sp-40)=g_eax;
    mesh_call(0x418cbd,FC_ENTRY(fc_guest_effectannulus),sp-44,6);
}

void fc_guest_ringhit(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_esi=MEM32(sp+4);
    unsigned sweep=(mesh_byte(g_esi+0x99)&4)!=0;
    uint32_t base=sp-(sweep?12:16);
    uint32_t owner=mesh_word(g_esi+0x1c),basis=g_esi+0x34;
    if (!sweep) MEM32(base)=g_ebx;
    player_test(owner);
    g_ecx=owner?mesh_word(owner+0x34):0;
    MEM32(base-4)=basis;
    g_edx=fc_frame_low16(basis,mesh_half(g_esi+0x1a));
    MEM32(base-8)=owner;
    g_eax=fc_frame_low8(owner,mesh_byte(g_esi+0xe));
    MEM32(base-12)=sweep;
    MEM32(base-16)=g_eax;
    MEM32(base-20)=g_edx;
    MEM32(base-24)=g_ecx;
    mesh_call(sweep?0x418b83:0x418c43,FC_ENTRY(fc_guest_effectanchor),base-28,6);
    if (sweep) ring_sweep(sp);
    else ring_overlap(sp);
    g_edx=fc_frame_low16(g_edx,mesh_half(g_esi+0x12));
    mesh_store16(g_esi+0x9a,g_edx);
    if (!sweep) g_ebx=MEM32(sp-16);
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

static void ring_touch(uint32_t sp,uint32_t site) {
    MEM32(sp-20)=g_esi;
    mesh_call(site,FC_ENTRY(fc_guest_ringhit),sp-24,1);
}

static void ring_done(void) {
    mesh_store8(g_esi+15,mesh_byte(g_esi+15)|1);
}

static void ring_darken(uint32_t sp) {
    uint32_t p=g_esi;
    if (mesh_byte(p+0x98)&1) return;
    g_eax=fc_frame_low16(g_eax,mesh_half(p+0x86));
    if (!(int16_t)g_eax) return;
    g_ecx=(uint32_t)(int16_t)g_eax;
    g_eax=fc_ring_delta(g_ecx,g_ebp);
    g_edx=fc_frame_low8(g_edx,0);
    /* A value reaching exactly zero survives this tick. */
    for (unsigned i=0;i<6;++i) {
        uint32_t q=p+0x89+i+(i>=3);
        g_edi=mesh_byte(q);
        g_ecx=fc_frame_low8(g_ecx,g_edi);
        if ((int32_t)g_eax>(int32_t)g_edi) {
            g_edx|=1u<<i;
            mesh_store8(q,0);
        } else {
            g_ecx=fc_frame_low8(g_ecx,g_edi-g_eax);
            mesh_store8(q,g_ecx);
        }
    }
    if ((uint8_t)g_edx==63) {
        g_edx=mesh_word(p+0x20);
        uint32_t damage=mesh_half(g_edx+0x2e);
        mesh_compare16(damage,0);
        if (damage) ring_touch(sp,0x41899e);
        ring_done();
    }
}

static void ring_advance(void) {
    uint32_t p=g_esi;
    mesh_store16(p+0x76,mesh_half(p+0x76)-g_ebp);
    int16_t remaining=(int16_t)mesh_half(p+0x76);
    if (remaining>0) return;
    FcRingClock clock=fc_ring_clock(remaining);
    mesh_store16(p+0x72,mesh_half(p+0x72)+clock.advance);
    int16_t cycle=(int16_t)mesh_half(p+0x74);
    mesh_store16(p+0x76,clock.countdown);
    int16_t index=(int16_t)mesh_half(p+0x72);
    g_ecx=mesh_i16(p+0x84);
    FcRingTile tile=fc_ring_tile(index,cycle,(int16_t)g_ecx);
    g_edi=tile.tile;
    mesh_store16(p+0x72,tile.tile);
    uint32_t u=tile.column*mesh_half(p+0x80);
    mesh_store16(p+0x7c,u+mesh_half(p+0x78));
    uint32_t v=tile.row*mesh_half(p+0x82);
    mesh_store16(p+0x7e,v+mesh_half(p+0x7a));
}

static void ring_orient(uint32_t sp) {
    uint32_t p=g_esi;
    g_edx=mesh_i16(p+0x68);
    g_eax=fc_ring_delta(g_edx,g_ebp);
    mesh_store16(p+0x12,mesh_half(p+0x12)+g_eax);
    g_eax=fc_frame_low16(g_eax,mesh_half(p+0x94));
    if (!(int16_t)g_eax && !mesh_half(p+0x96)) return;
    g_ecx=fc_ring_rotate(mesh_half(p+0x90),(uint32_t)(int16_t)g_eax,g_ebp);
    uint32_t speed=mesh_i16(p+0x96);
    uint32_t pitch=fc_ring_rotate(mesh_half(p+0x92),speed,g_ebp);
    mesh_store16(p+0x90,g_ecx);
    mesh_store16(p+0x92,pitch);
    MEM32(sp-20)=p+0x34;
    MEM32(sp-24)=0;
    player_sub(1024,pitch);
    g_edx=1024-pitch;
    MEM32(sp-28)=g_edx;
    MEM32(sp-32)=g_eax=g_ecx;
    mesh_call(0x418abd,FC_ENTRY(fc_guest_worldbasis),sp-36,4);
}

static void ring_decay(void) {
    uint32_t p=g_esi;
    g_eax=fc_frame_low16(g_eax,mesh_half(p+0x6a));
    if ((int16_t)g_eax<=0) return;
    g_ecx=(uint32_t)(int16_t)g_eax;
    g_eax=4096;
    g_edx=fc_shift_signed(g_ecx*g_ebp,7);
    mesh_store16(p+0x68,mesh_half(p+0x68)-g_edx);
    if ((int16_t)mesh_half(p+0x68)<4096) {
        mesh_store16(p+0x68,4096);
        mesh_store16(p+0x6a,0);
    }
}

static void ring_contact(uint32_t sp) {
    uint32_t p=g_esi;
    g_eax=mesh_word(p+0x20);
    if (mesh_half(g_eax+0x2e)) {
        g_ecx=mesh_word(0x511f40)&3;
        if (g_ecx==3) {
            player_flags(FK_NARROW(FK_CMP,24),3u<<24,3u<<24,0);
            ring_touch(sp,0x418b08);
        }
    }
    g_eax=fc_frame_low16(g_eax,mesh_half(p+0x12));
    if ((int16_t)g_eax<(int16_t)mesh_half(p+0x6e)) return;
    g_edx=mesh_word(p+0x20);
    if (mesh_half(g_edx+0x2e)) {
        uint32_t last=mesh_half(p+0x9a);
        mesh_compare16(last,g_eax);
        if (last!=(uint16_t)g_eax) ring_touch(sp,0x418b2d);
    }
    ring_done();
}

void fc_guest_ringstep(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    g_ebx=0;
    g_esi=MEM32(sp+4);
    if (g_esi) {
        MEM32(sp-12)=g_edi;
        MEM32(sp-16)=g_ebp;
        g_ebp=MEM32(sp+8);
        while (g_esi) {
            if (!(mesh_byte(g_esi+15)&8)) {
                ring_darken(sp);
                ring_advance();
                ring_orient(sp);
                ring_decay();
                ring_contact(sp);
            }
            g_esi=mesh_word(g_esi);
        }
        g_ebp=MEM32(sp-16);
        g_edi=MEM32(sp-12);
    }
    player_sub(0,0);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Sixteen 8-byte descriptors in the caller's live work area. */
static void dome_configure(uint32_t base) {
    FcDomePatch patches[16];
    uint16_t radius=MEM16(base+0x118);
    g_ebx=MEM32(base+0x110);
    unsigned mode=mesh_byte(g_ebx+PC_DOME_FLAGS);
    unsigned count=fc_dome_patches(radius,mode,patches);
    for (unsigned i=0;i<count;++i) {
        uint32_t p=base+0x50+8*i;
        for (unsigned j=0;j<3;++j) MEM16(p+j*2)=patches[i].scale[j];
        MEM8(p+6)=patches[i].x;
        MEM8(p+7)=patches[i].z;
    }
    g_ebp=MEM32(base+28)=count;
    MEM8(base+19)=mode;
    MEM8(base+27)=0;
    MEM8(base+35)=mode&FC_DOME_FORWARD;
    int steps=(int32_t)mesh_i8(g_ebx+PC_DOME_COLUMN_STEPS);
    for (unsigned i=0;i<3;i++) {
        unsigned start=MEM8(base+0x11c+4*i),end=MEM8(base+0x128+4*i);
        MEM8(base+37+i)=start;
        MEM16(base+40+2*i)=start*16;
        uint32_t change=fc_dome_gradient(start,end,steps);
        if (i<2) MEM16(base+46+2*i)=change;
        else g_eax=change;
    }
}

static void dome_camera(uint32_t base) {
    g_esi=MEM32(base+0x114);
    MEM16(base+50)=g_eax;
    uint32_t camera=mesh_word(PC_VIEW);
    for (unsigned i=0;i<3;++i) {
        uint32_t center=mesh_word(g_esi+36+4*i);
        uint32_t eye=mesh_word(camera+PC_VIEW_EYE+4*i);
        MEM32(base+0xd0+4*i)=center-eye;
        if (i==2) {
            g_edi=eye;
            player_sub(center,eye);
        }
    }
    MEM32(base-4)=1;
    MEM32(base-8)=g_edx=base+0x100;
    MEM32(base-12)=g_ecx=base+0xd0;
    MEM32(base-16)=g_eax=camera+PC_VIEW_MATRIX;
    mesh_call(0x418436,FC_ENTRY(fc_guest_transform_many),base-20,4);
    g_eax=fc_frame_low8(g_eax,mesh_byte(g_ebx+PC_DOME_FLAGS));
    if (g_eax&FC_DOME_USE_BASIS) {
        camera=mesh_word(PC_VIEW);
        MEM32(base-4)=3;
        MEM32(base-8)=g_edx=base+0xdc;
        MEM32(base-12)=g_esi;
        player_add(camera,PC_VIEW_MATRIX);
        MEM32(base-16)=g_eax=camera+PC_VIEW_MATRIX;
        mesh_call(0x418459,FC_ENTRY(fc_guest_transform_many),base-20,4);
    } else {
        camera=mesh_word(PC_VIEW);
        mesh_copy(base+0xdc,camera+PC_VIEW_MATRIX,9);
        g_ecx=0;
        g_edi=base+0x100;
    }
}

static void dome_project(uint32_t base) {
    g_esi=0;
    player_test(g_ebp);
    if ((int32_t)g_ebp>0) {
        g_edi=base+0x50;
        do {
            g_edx=fc_frame_low16(g_edx,mesh_half(g_ebx+PC_DOME_VERTEX_COUNT));
            g_eax=mesh_word(g_ebx+PC_DOME_VERTICES);
            g_ecx=mesh_word(g_ebx+PC_DOME_POINTS);
            MEM32(base-4)=g_esi;
            MEM32(base-8)=g_edi;
            MEM32(base-12)=g_edx;
            MEM32(base-16)=g_eax;
            MEM32(base-20)=g_ecx;
            mesh_call(0x418492,FC_ENTRY(fc_guest_domepoint),base-24,5);
            ++g_esi;
            g_edi+=8;
            player_sub(g_esi,g_ebp);
        } while ((int32_t)g_esi<(int32_t)g_ebp);
    }
    uint32_t n=mesh_i16(g_ebx+PC_DOME_VERTEX_COUNT);
    g_eax=mesh_word(g_ebx+PC_DOME_POINTS);
    MEM32(base-4)=g_ecx=g_ebp*n;
    MEM32(base-8)=g_eax;
    MEM32(base-12)=g_eax;
    MEM32(base-16)=g_edx=base+0xdc;
    mesh_call(0x4184b9,FC_ENTRY(fc_guest_model_local),base-20,4);
    g_eax=mesh_i16(g_ebx+PC_DOME_VERTEX_COUNT);
    g_ebp*=g_eax;
    g_ecx=mesh_word(g_ebx+PC_DOME_MASKS);
    g_edx=mesh_word(g_ebx+PC_DOME_POINTS);
    MEM32(base-4)=g_ebp;
    MEM32(base-8)=g_ecx;
    MEM32(base-12)=g_edx;
    mesh_call(0x4184d1,FC_ENTRY(fc_guest_projectpoints),base-16,3);
    if (mesh_byte(g_ebx+PC_DOME_FLAGS)&FC_DOME_HALF_COLUMN_STEPS) {
        unsigned skip=mesh_byte(g_ebx+PC_DOME_ROW_STEPS);
        MEM8(base+19)=skip*mesh_byte(g_ebx+PC_DOME_COLUMN_STEPS);
    } else MEM8(base+19)=0;
}

/* Return the previous and current RGB triplets in packet order. */
static void dome_band(uint32_t base) {
    if ((int8_t)--MEM8(base+19)>=0) return;
    MEM8(base+19)=mesh_byte(g_ebx+PC_DOME_ROW_STEPS)-1;
    MEM8(base+27)=1;
    MEM32(base+64)=MEM32(base+36)&0xffffff00u;
    /* The last channel's live scratch word supplies the high bits
     * used for the next address calculation on early exit. */
    MEM16(base+40)+=MEM16(base+46);
    g_ecx=MEM32(base+40);
    MEM16(base+42)+=MEM16(base+48);
    g_eax=mesh_color(base+42);
    MEM8(base+37)=(uint8_t)(g_ecx>>4);
    MEM16(base+44)+=MEM16(base+50);
    g_edx=fc_shift_signed(MEM32(base+44),4);
    MEM8(base+38)=(uint8_t)(g_eax>>4);
    MEM8(base+39)=(uint8_t)g_edx;
    MEM32(base+56)=g_ebp=MEM32(base+36)&0xffffff00u;
}

/* Read all visibility codes before publishing a triangle or quad.
 * Signed vertex indices and the word above each selected depth survive
 * in the original scratch frame, even when only the low half is used. */
static int dome_packet(uint32_t base) {
    uint32_t face=g_esi,points=g_edx,flags=g_eax;
    unsigned quad=mesh_byte(face)==4;
    uint32_t third=mesh_i8(face+3);
    uint32_t fourth=quad?mesh_i8(face+4):0;
    uint32_t mask=mesh_byte(flags+third);
    if (quad) mask|=mesh_byte(flags+fourth);
    mask|=mesh_byte(flags+mesh_i8(face+2));
    uint32_t first=mesh_i8(face+1);
    mask|=mesh_byte(flags+first);
    if (mask!=0xc0) {
        if (quad) g_ebp=MEM32(base+56);
        return 0;
    }
    uint32_t second=mesh_i8(face+2);
    uint32_t near=fc_frame_low16(first,mesh_half(points+first*8+4));
    near=fc_dome_depth(near,fc_frame_low16(second,mesh_half(points+second*8+4)));
    third=mesh_i8(face+3);
    uint32_t depth=fc_frame_low16(third,mesh_half(points+third*8+4));
    near=fc_dome_depth(depth,near);
    if (quad) near=fc_dome_depth(fc_frame_low16(depth,mesh_half(points+fourth*8+4)),near);
    MEM32(base+20)=near;
    uint32_t packet=g_ecx=mesh_word(FC_DRAW_CURSOR);
    mesh_store(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    uint32_t old=MEM32(base+64);
    if (quad) {
        g_ebp=MEM32(base+56);
        mesh_store8(packet+FC_DRAW_COMMAND,0x5c);
        mesh_store8(packet+FC_DRAW_BLEND,2);
        mesh_store(fc_draw_colour(packet,3),old);
    }
    mesh_store(packet+FC_DRAW_COLOUR,old);
    mesh_store(fc_draw_colour(packet,2),g_ebp);
    mesh_store(fc_draw_colour(packet,1),g_ebp);
    if (quad) {
        mesh_store16(fc_draw_x(packet,3),mesh_half(points+fourth*8));
        mesh_store16(fc_draw_y(packet,3),mesh_half(points+fourth*8+2));
        g_eax=MEM32(base+76);
    } else {
        mesh_store8(packet+FC_DRAW_COMMAND,0x5b);
        mesh_store8(packet+FC_DRAW_BLEND,2);
    }
    return 1;
}

static void dome_vertices(uint32_t base) {
    uint32_t packet=g_ecx;
    for (unsigned i=0;i<6;i++) {
        uint32_t index=mesh_i8(g_esi+1+i/2);
        uint32_t v=mesh_half(g_edx+8*index+2*(i&1));
        if (i==5) mesh_store8(packet+FC_DRAW_FORMAT,7);
        mesh_store16(packet+FC_DRAW_XY+2*i,v);
    }
    mesh_store(packet,(uint32_t)(int16_t)MEM16(base+20)-256);
}

static void dome_render(unsigned resume) {
    uint32_t base=g_esp;
    switch (resume) {
        case 0:
            base-=268;
            fc_frame_save(base+16);
            dome_configure(base);
            break;
        case 1:break;
        case 2:goto project;
        case 3:goto start;
        case 4:goto band;
        case 5:goto packet;
        case 6:goto vertices;
        case 7:g_ebp=MEM32(base+56); /* fall through */
        case 8:g_ebx=MEM32(base+272);goto next_patch;
        case 9:goto next_patch;
        case 10:goto next_face;
    }
    dome_camera(base);
project:
    dome_project(base);
start:
    g_eax=MEM32(base+68)=0;
    if ((int16_t)mesh_half(g_ebx+PC_DOME_FACE_COUNT)<=0) goto done;
    g_ebp=MEM32(base+56);
    MEM32(base+60)=0;
band:
    dome_band(base);
    if (!MEM8(base+27)) goto next_face;
    g_esi=mesh_word(g_ebx+PC_DOME_FACES)+MEM32(base+60);
    g_ecx=MEM32(base+28);
    g_edx=mesh_word(g_ebx+PC_DOME_POINTS);
    MEM32(base+76)=g_eax=mesh_word(g_ebx+PC_DOME_MASKS);
    if ((int32_t)g_ecx<=0) goto next_face;
    MEM32(base+72)=g_ecx;
packet:
    if (!dome_packet(base)) goto next_patch;
vertices:
    dome_vertices(base);
next_patch:
    g_ecx=mesh_i16(g_ebx+PC_DOME_VERTEX_COUNT);
    g_eax+=g_ecx;
    g_edx+=g_ecx*8;
    MEM32(base+76)=g_eax;
    g_ecx=--MEM32(base+72);
    if (g_ecx) goto packet;
next_face:
    g_ecx=mesh_i16(g_ebx+PC_DOME_FACE_COUNT);
    g_eax=++MEM32(base+68);
    MEM32(base+60)+=5;
    if ((int32_t)g_eax<(int32_t)g_ecx) goto band;
done:
    fc_frame_return(base+16);
    player_add(base+16,252);
    g_esp=base+272;
}

void fc_guest_domedraw(void) { dome_render(0); }
void fc_guest_resume_domedraw_0(void) { dome_render(1); }
void fc_guest_resume_domedraw_1(void) { dome_render(2); }
void fc_guest_resume_domedraw_2(void) { dome_render(3); }
void fc_guest_resume_domedraw_3(void) { dome_render(4); }
void fc_guest_resume_domedraw_4(void) { dome_render(5); }
void fc_guest_resume_domedraw_5(void) { dome_render(6); }
void fc_guest_resume_domedraw_6(void) { dome_render(7); }
void fc_guest_resume_domedraw_7(void) { dome_render(8); }
void fc_guest_resume_domedraw_8(void) { dome_render(9); }
void fc_guest_resume_domedraw_9(void) { dome_render(10); }

/* The camera-relative translation follows a 3x3 matrix at offset
 * 0xcc in the caller's live work area. */
static int ring_camera(uint32_t s) {
    uint32_t p=g_ebp=MEM32(s+640);
    MEM32(s+32)=0;
    g_eax=fc_frame_low16(g_eax,mesh_half(p+0x70));
    g_ecx=fc_frame_low16(g_ecx,mesh_half(p+0x12));
    uint32_t divisions=mesh_i16(p+0x64);
    g_ebx=fc_frame_low16(g_ebx,fc_shift_signed(divisions,3));
    MEM32(s+20)=g_edx=g_ecx+g_eax;
    unsigned doubled=mesh_byte(p+0x98)&16;
    if (doubled) MEM32(s+100)=g_ecx+2*g_eax;
    MEM32(s+104)=doubled?6:4;
    uint32_t owner=mesh_word(p+0x1c);
    player_test(owner);
    g_ecx=owner?mesh_word(owner+0x34):0;
    g_edx=fc_frame_low8(g_edx,mesh_byte(p+14));
    MEM32(s-4)=g_esi=p+0x34;
    MEM32(s-8)=owner;
    g_eax=fc_frame_low16(owner,mesh_half(p+0x1a));
    MEM32(s-12)=1;
    MEM32(s-16)=g_edx;
    MEM32(s-20)=g_eax;
    MEM32(s-24)=g_ecx;
    mesh_call(0x418e53,FC_ENTRY(fc_guest_effectanchor),s-28,6);

    g_edi=g_eax;
    g_eax=MEM32(s+644);
    for (unsigned i=0;i<3;i++) {
        uint32_t center=mesh_word(g_edi+36+4*i);
        uint32_t origin=mesh_word(g_eax+4*i);
        MEM32(s+112+4*i)=center-origin;
        if (i==2) {
            g_ecx=center-origin;
            player_sub(center,origin);
        }
    }
    MEM32(s-4)=g_edx=s+112;
    mesh_call(0x418e8a,FC_ENTRY(fc_guest_length),s-8,1);
    g_ecx=mesh_i16(p+0x12)<<4;
    g_eax-=g_ecx;
    if ((int32_t)g_eax>=0x20000) return 0;

    uint32_t camera=mesh_word(PC_VIEW);
    for (unsigned i=0;i<3;++i) {
        uint32_t center=mesh_word(g_edi+36+4*i);
        uint32_t origin=mesh_word(camera+PC_VIEW_EYE+4*i);
        MEM32(s+112+4*i)=center-origin;
        if (i==2) player_sub(center,origin);
    }
    MEM32(s-4)=1;
    MEM32(s-8)=g_ecx=s+240;
    MEM32(s-12)=g_edx=s+112;
    MEM32(s-16)=g_eax=camera+PC_VIEW_MATRIX;
    mesh_call(0x418ee2,FC_ENTRY(fc_guest_transform_many),s-20,4);
    if (mesh_byte(p+0x98)&32) {
        mesh_copy(s+204,g_esi,9);
        g_ecx=0;
        g_edi=s+240;
    } else {
        camera=mesh_word(PC_VIEW);
        MEM32(s-4)=3;
        MEM32(s-8)=g_eax=s+204;
        MEM32(s-12)=g_edi;
        player_add(camera,PC_VIEW_MATRIX);
        MEM32(s-16)=g_ecx=camera+PC_VIEW_MATRIX;
        mesh_call(0x418f19,FC_ENTRY(fc_guest_transform_many),s-20,4);
    }
    g_ecx=fc_frame_low16(g_ecx,mesh_half(p+0x98));
    int parts=(int16_t)g_ebx;
    FcRingLayout layout=fc_ring_layout(parts,g_ecx);
    g_edx=parts?(uint32_t)(512%parts):0;
    MEM32(s+128)=layout.step;
    MEM32(s+148)=layout.octants;
    g_ebx=fc_frame_low16(g_ebx,layout.segments);
    MEM32(s+84)=0;
    MEM32(s+108)=g_eax=layout.segments;
    if ((int32_t)layout.segments<=0) return 0;
    MEM32(s+132)=(uint32_t)(int16_t)MEM16(s+20);
    MEM32(s+144)=layout.wrap;
    player_flags(FK_DEC,(uint32_t)parts,1,0);
    g_esi=layout.segments;
    return 1;
}

static void ring_sincos(uint32_t s,uint32_t site) {
    MEM32(s-4)=g_edx=s+28;
    MEM32(s-8)=g_eax=s+24;
    MEM32(s-12)=g_ecx=MEM32(s+32);
    mesh_call(site,FC_ENTRY(fc_guest_sincos),s-16,3);
}

static uint32_t ring_point(uint32_t address,uint32_t x,uint32_t z,uint32_t size) {
    MEM16(address)=fc_dome_component(x,size);
    uint32_t last=fc_dome_component(z,size);
    MEM16(address+2)=last;
    return last;
}

static void ring_begin_arc(uint32_t s) {
    g_edi=MEM32(s+132);
    ring_sincos(s,0x418fa0);
    uint32_t inner=mesh_i16(g_ebp+0x12);
    uint32_t x=MEM32(s+24)=fc_shift_signed(MEM32(s+24),4);
    uint32_t z=MEM32(s+28)=fc_shift_signed(MEM32(s+28),4);
    g_ebx=ring_point(s+156,x,z,inner);
    ring_point(s+164,x,z,g_edi);
    if (mesh_byte(g_ebp+0x98)&16)
        ring_point(s+188,x,z,(uint32_t)(int16_t)MEM16(s+100));
    uint32_t current=MEM32(s+84),last=MEM32(s+144);
    if (current==last) {
        MEM32(s+32)=512;
        player_sub(current,last);
    } else {
        uint32_t step=MEM32(s+128);
        player_add(MEM32(s+32),step);
        MEM32(s+32)+=step;
    }
}

static void ring_end_arc(uint32_t s) {
    ring_sincos(s,0x419067);
    unsigned flags=mesh_byte(g_ebp+0x98);
    uint32_t x=MEM32(s+24)=fc_shift_signed(MEM32(s+24),4);
    uint32_t z=MEM32(s+28)=fc_shift_signed(MEM32(s+28),4);
    if (flags&16) ring_point(s+196,x,z,(uint32_t)(int16_t)MEM16(s+100));
    ring_point(s+172,x,z,g_edi);
    uint32_t style=mesh_word(g_ebp+0x98);
    ring_point(s+180,x,z,mesh_i16(g_ebp+0x12));
    MEM32(s+136)=g_edi=4+((style&16)>>3);
    g_ebx=0;
}

/* Reflect each radial strip through the eight octants. A half or
 * partial span uses the same permutation table and point stride. */
static int ring_octants(uint32_t s,unsigned resume) {
    switch (resume) {
        case 4:goto rotate;
        case 5:goto assign;
        case 6:goto end;
    }
    for (;;) {
        if ((int32_t)g_edi>0) {
            uint32_t flip=mesh_word(0x48b780+4*g_ebx);
            MEM32(s+20)=g_edi;
            MEM32(s+124)=flip&4;
            MEM32(s+152)=flip&2;
            MEM32(s+140)=flip&1;
            g_ecx=s+158;
            g_edx=s+254+48*g_ebx;
            do {
rotate:
                if (MEM32(s+124)) {
                    MEM32(s+16)=mesh_i16(g_ecx-2);
                    g_edi=mesh_i16(g_ecx);
                } else {
                    MEM32(s+16)=mesh_i16(g_ecx);
                    g_edi=mesh_i16(g_ecx-2);
                }
assign:
                mesh_store16(g_edx-2,MEM32(s+140)?0-g_edi:g_edi);
                mesh_store16(g_edx,0);
                uint32_t z=MEM32(s+16);
                mesh_store16(g_edx+2,MEM32(s+152)?0-z:z);
                g_ecx+=8;
                g_edx+=8;
            } while (--MEM32(s+20));
            g_edi=MEM32(s+136);
        }
end:
        if (g_ebx==1 && (mesh_word(g_ebp+0x98)&0x400)) break;
        if ((int32_t)++g_ebx>=8) break;
    }
    g_eax=(uint32_t)(int16_t)MEM16(s+148);
    player_test(g_eax);
    if ((int32_t)g_eax<=0) return 0;
    MEM32(s+20)=g_eax;
    MEM32(s+16)=s+252;
    return 1;
}

static uint32_t ring_allocate(void) {
    uint32_t packet=mesh_word(FC_DRAW_CURSOR);
    mesh_store(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    return packet;
}

/* The outer strip joins the next pair of samples in reverse order. */
static void ring_vertices(uint32_t s,uint32_t packet,unsigned outer) {
    static const uint8_t offsets[][4]={{36,44,52,60},{76,52,44,68}};
    for (unsigned i=0;i<4;i++) mesh_store(packet+FC_DRAW_XY+4*i,MEM32(s+offsets[outer][i]));
}

static void ring_texture(uint32_t s,unsigned outer) {
    uint32_t p=g_ebp;
    uint32_t packet=mesh_word(FC_DRAW_CURSOR);
    /* The first request acquires the texture before advancing the cursor. */
    uint32_t texture=outer?0:mesh_word(0x50dc34);
    mesh_store(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    if (outer) texture=mesh_word(0x50dc34);
    mesh_store(packet+FC_DRAW_PALETTE,mesh_word(texture+48)+0x4000);
    uint32_t palette=mesh_word(mesh_word(0x50dc34)+36);
    mesh_store8(packet+FC_DRAW_FORMAT,(palette>>16)&15);
    uint32_t page=mesh_word(mesh_word(0x50dc34)+40);
    mesh_store8(packet+FC_DRAW_SLOT,5);
    mesh_store(packet+FC_DRAW_PIXELS,page);
    mesh_store8(packet+FC_DRAW_COMMAND,0xac);
    uint32_t u=mesh_byte(p+124);
    mesh_store8(fc_draw_uv(packet,2),u);
    mesh_store8(fc_draw_uv(packet,3),u);
    uint32_t width=mesh_byte(p+128);
    u=fc_ring_side(mesh_byte(p+124),width);
    mesh_store8(fc_draw_uv(packet,1),u);
    mesh_store8(packet+FC_DRAW_UV,u);
    uint32_t v=mesh_byte(p+126);
    mesh_store8(fc_draw_uv(packet,0)+1,v);
    mesh_store8(fc_draw_uv(packet,3)+1,v);
    uint32_t height=mesh_byte(p+130);
    v=mesh_byte(p+126);
    g_ebx=fc_frame_low8(g_ebx,v);
    mesh_store8(packet+FC_DRAW_COLOUR,64);
    v=fc_ring_side(v,height);
    mesh_store8(fc_draw_uv(packet,2)+1,v);
    mesh_store8(fc_draw_uv(packet,1)+1,v);
    ring_vertices(s,packet,outer);
    if (outer) {
        g_edx=(uint32_t)(int16_t)MEM16(s+72);
        mesh_store(packet,fc_ring_average(MEM16(s+80),MEM16(s+56),MEM16(s+48),MEM16(s+72)));
    } else {
        g_edx=(uint32_t)(int16_t)g_esi;
        mesh_store(packet,g_edx);
    }
}

static uint32_t ring_depth(uint32_t s) {
    uint32_t depths[6];
    unsigned count=(uint16_t)g_ecx?6:4;
    for (unsigned i=0;i<count;++i) depths[i]=MEM32(s+40+i*8);
    return fc_ring_nearest(depths,count);
}

static void ring_additive(uint32_t s) {
    uint32_t packet=ring_allocate();
    g_esi-=256;
    g_ecx=fc_frame_low8(packet+FC_DRAW_PACKET_BYTES,g_ebx|0x54);
    for (unsigned i=0;;++i) {
        if (i) {
            g_ebx=mesh_word(FC_DRAW_CURSOR)+FC_DRAW_PACKET_BYTES;
            packet=g_ebx-FC_DRAW_PACKET_BYTES;
            mesh_store(FC_DRAW_CURSOR,g_ebx);
            mesh_store8(packet+FC_DRAW_COMMAND,g_ecx);
            mesh_store8(packet+FC_DRAW_BLEND,2);
        } else {
            mesh_store8(packet+FC_DRAW_BLEND,2);
            mesh_store8(packet+FC_DRAW_COMMAND,g_ecx);
        }
        mesh_store(fc_draw_colour(packet,3),g_edx);
        mesh_store(packet+FC_DRAW_COLOUR,g_edx);
        mesh_store(fc_draw_colour(packet,2),g_edi);
        mesh_store(fc_draw_colour(packet,1),g_edi);
        mesh_store8(packet+FC_DRAW_FORMAT,7);
        ring_vertices(s,packet,i);
        g_edx=i?MEM32(s+68):g_edx;
        uint32_t depth=(uint32_t)(int16_t)g_esi;
        mesh_store(packet,depth);
        if (i) break;
        g_ebx=depth;
        if (!(mesh_byte(g_ebp+0x98)&16)) break;
    }
}

static void ring_shaded(uint32_t s) {
    g_esi-=256;
    unsigned kind=(g_ebx|0x54)&255;
    for (unsigned i=0;;++i) {
        uint32_t packet=ring_allocate();
        if (i) g_edi=packet+FC_DRAW_PACKET_BYTES;
        mesh_store8(packet+FC_DRAW_COMMAND,kind);
        mesh_store8(packet+FC_DRAW_BLEND,1);
        uint32_t inner=mesh_word(g_ebp+0x88);
        mesh_store(fc_draw_colour(packet,3),inner);
        mesh_store(packet+FC_DRAW_COLOUR,inner);
        uint32_t rim=mesh_word(g_ebp+0x8c);
        mesh_store8(packet+FC_DRAW_FORMAT,7);
        mesh_store(fc_draw_colour(packet,2),rim);
        mesh_store(fc_draw_colour(packet,1),rim);
        ring_vertices(s,packet,i);
        g_edx=(uint32_t)(int16_t)g_esi;
        mesh_store(packet,g_edx);
        if (i || !(mesh_byte(g_ebp+0x98)&16)) break;
    }
}

/* Emit a strip only if the combined clip mask allows its entire face. */
static void ring_project(uint32_t s) {
    MEM32(s-4)=g_edi=MEM32(s+104);
    MEM32(s-8)=g_edx=s+36;
    MEM32(s-12)=g_eax=MEM32(s+16);
    MEM32(s-16)=g_ecx=s+204;
    mesh_call(0x419206,FC_ENTRY(fc_guest_model_local),s-20,4);
    MEM32(s-4)=g_edi;
    MEM32(s-8)=g_edx=s+88;
    MEM32(s-12)=g_eax=s+36;
    mesh_call(0x419219,FC_ENTRY(fc_guest_projectpoints),s-16,3);
    unsigned mask=MEM8(s+88)|MEM8(s+89)|MEM8(s+90)|MEM8(s+91);
    g_edx=mesh_half(g_ebp+0x98);
    g_ecx=g_edx&16;
    if (g_ecx) {
        g_ebx=MEM8(s+93);
        g_edi=MEM8(s+92)|g_ebx;
        mask|=g_edi;
    }
    if (mask!=0xc0) return;
    g_ebx=(g_edx&12)?8:0;
    if (g_edx&1) {
        ring_texture(s,0);
        if (mesh_byte(g_ebp+0x98)&16) ring_texture(s,1);
    } else if (g_edx&4) {
        g_edx=mesh_word(g_ebp+0x88)&0xffffff00u;
        g_edi=mesh_word(g_ebp+0x8c)&0xffffff00u;
        g_esi=ring_depth(s);
        ring_additive(s);
    } else {
        g_esi=ring_depth(s);
        ring_shaded(s);
    }
}

static void ring_render(unsigned resume) {
    uint32_t s=g_esp;
    switch (resume) {
        case 0:
            s-=636;
            fc_frame_save(s+16);
            if (!ring_camera(s)) goto finish;
            break;
        case 1:break;
        case 2:goto end_arc;
        case 3:case 4:case 5:case 6:goto octants;
        case 7:goto project;
        case 8:g_esi=g_eax; /* fall through */
        case 9:ring_additive(s); goto next;
        case 10:g_esi=ring_depth(s);goto shaded;
        case 11:g_esi=g_eax; /* fall through */
        case 12:
shaded:
            ring_shaded(s);goto next;
        case 13:goto next;
        case 14:goto advance;
    }
    do {
        ring_begin_arc(s);
end_arc:
        ring_end_arc(s);
octants:
        if (ring_octants(s,resume)) {
            do {
project:
                ring_project(s);
next:
                g_ecx=MEM32(s+16)+48;
                player_flags(FK_DEC,MEM32(s+20),1,g_ecx<48);
                MEM32(s+16)=g_ecx;
            } while (--MEM32(s+20));
        }
advance:
        resume=0;
        g_ecx=MEM32(s+108);
        g_eax=++MEM32(s+84);
        player_sub(g_eax,g_ecx);
    } while ((int32_t)g_eax<(int32_t)g_ecx);
finish:
    fc_frame_return(s+16);
    player_add(s+16,620);
    g_esp=s+640;
}

void fc_guest_ringdraw(void) { ring_render(0); }
void fc_guest_resume_ringdraw_0(void) { ring_render(1); }
void fc_guest_resume_ringdraw_1(void) { ring_render(2); }
void fc_guest_resume_ringdraw_2(void) { ring_render(3); }
void fc_guest_resume_ringdraw_3(void) { ring_render(4); }
void fc_guest_resume_ringdraw_4(void) { ring_render(5); }
void fc_guest_resume_ringdraw_5(void) { ring_render(6); }
void fc_guest_resume_ringdraw_6(void) { ring_render(7); }
void fc_guest_resume_ringdraw_7(void) { ring_render(8); }
void fc_guest_resume_ringdraw_8(void) { ring_render(9); }
void fc_guest_resume_ringdraw_9(void) { ring_render(10); }
void fc_guest_resume_ringdraw_10(void) { ring_render(11); }
void fc_guest_resume_ringdraw_11(void) { ring_render(12); }
void fc_guest_resume_ringdraw_12(void) { ring_render(13); }
void fc_guest_resume_ringdraw_13(void) { ring_render(14); }
