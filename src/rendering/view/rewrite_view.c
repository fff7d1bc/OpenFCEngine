/* Camera states use the original fixed-point coordinates and PC
 * update interval. Keep the lookups, writes and child calls ordered. */
#include "native_view.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/missions/native_region.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/player/camera_options.h"
#include "rewrite_view_layout.h"
#include "math/native_vector.h"
#include "core/abi/rewrite_simulation_frame.h"

static inline void view_store(uint32_t p,uint32_t v) { sim_write(p,v,4); }
static inline void view_half(uint32_t p,uint32_t v) { sim_write(p,v,2); }

void fc_guest_viewshake(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    uint32_t at=sim_word(g_eax+0xac)+0xd0;
    g_ecx=sim_i16(at);
    player_sub(g_ecx,255);
    if ((int32_t)g_ecx<=255) {
        uint32_t impulse=MEM32(sp+8);
        g_edx=impulse>>31?3:0;
        g_eax=fc_view_kick(impulse);
        player_add(g_ecx,g_eax);
        g_ecx+=g_eax;
        view_half(at,g_ecx);
    }
    g_esp=sp+4;
}

static FcRegionAxis view_region_axis(uint32_t p,uint32_t margin,unsigned center,unsigned half) {
    uint32_t origin=sim_i16(g_ecx+center);
    /* The half-extent read observes the gap already in EDX. */
    g_edx=fc_view_gap(sim_word(p),origin,margin);
    int16_t extent=(int16_t)sim_read(g_ecx+half,2);
    return fc_region_camera_axis(g_edx,extent);
}

void fc_guest_viewregion(void) {
    uint32_t sp=g_esp;
    g_ecx=sim_word(PC_REGION_HEAD);
    fc_frame_save(sp);
    uint32_t p=MEM32(sp+4),margin=MEM32(sp+8);
    g_esp=sp+4;
    /* The camera checks X and Z only, even when contact is disabled. */
    for (;g_ecx;g_ecx=sim_word(g_ecx+PC_REGION_NEXT)) {
        if (!(sim_read(g_ecx+PC_REGION_FLAGS,1)&FC_REGION_CAMERA)) continue;
        if (!view_region_axis(p,margin,PC_REGION_X,PC_REGION_HALF_X).inside) continue;
        FcRegionAxis depth=view_region_axis(p+8,margin,PC_REGION_Z,PC_REGION_HALF_Z);
        if (depth.inside) {
            player_sub(g_edx,depth.extent);
            g_eax=1;
            return;
        }
    }
    player_test(g_eax=0);
}

void fc_guest_viewfind(void) {
    g_eax=sim_word(0x4a1d44);
    if (g_eax) g_ecx=MEM32(g_esp+4);
    g_esp+=4;
    while (g_eax) {
        if (sim_word(g_eax+136)==g_ecx) {
            player_sub(g_ecx,g_ecx);
            return;
        }
        g_eax=sim_word(g_eax+140);
    }
    player_test(0);
}

void fc_guest_viewselect(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_eax=MEM32(sp+4);
    sim_call(0x4348e5,FC_ENTRY(fc_guest_viewfind),sp-8,1);
    view_store(PC_VIEW,g_eax);
    g_esp=sp+4;
}

void fc_guest_viewpoint(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    player_sub(g_ebp,44);
    MEM32(sp-52)=g_ebx;
    MEM32(sp-56)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-60)=g_edi;
    /* Save a copy first. Output can share storage with the anchor. */
    for (unsigned i=0;i<12;i+=4) MEM32(sp-48+i)=sim_word(g_esi+i);
    MEM32(sp-64)=g_ecx=sp-20;
    MEM32(sp-68)=g_edx=sp-24;
    MEM32(sp-72)=g_eax=MEM32(sp+8);
    sim_call(0x44546b,FC_ENTRY(fc_guest_sincos),sp-76,3);
    uint32_t motion=MEM32(sp+24);
    uint32_t x=sim_word(motion);
    uint32_t y=sim_word(motion+4);
    uint32_t z=sim_word(motion+8);
    g_edi=sim_word(g_esi+4);
    FcViewOffset offset=fc_view_offset(g_edi,x,y,z,MEM32(sp+20),MEM32(sp+32),MEM32(sp+36));
    g_ebx=0;
    MEM32(sp+20)=offset.height;
    uint32_t fixed=sim_word(PC_ACTIVATION_CENTER);
    if (fixed) {
        offset.x=offset.y=offset.z=0;
        player_test(0);
    } else player_sub(0,0);
    MEM32(sp-36)=offset.x;
    MEM32(sp-32)=g_esi=offset.y;
    MEM32(sp-28)=offset.z;
    MEM32(sp-64)=g_ecx=sp+4;
    MEM32(sp-68)=g_edx=sp+8;
    MEM32(sp-72)=g_eax=MEM32(sp+16);
    sim_call(0x44551a,FC_ENTRY(fc_guest_sincos),sp-76,3);
    FcViewOrbit orbit=fc_view_orbit(offset,MEM32(sp+4),MEM32(sp+8),MEM32(sp-24),MEM32(sp-20));
    MEM32(sp+24)=orbit.radius;
    MEM32(sp+32)=g_eax=orbit.front;
    g_ebx=orbit.side;
    g_esi=orbit.along_z;
    g_edi=orbit.along_x;
    player_test(g_eax);
    g_ecx=MEM32(sp+12);
    MEM32(sp-64)=g_edx=sp-12;
    MEM32(sp-68)=g_eax=sp-8;
    MEM32(sp-72)=g_ecx;
    sim_call(0x445640,FC_ENTRY(fc_guest_sincos),sp-76,3);
    g_ecx=MEM32(sp+28);
    uint32_t retreat=fc_fixed_product(MEM32(sp-8),orbit.radius);
    view_store(g_ecx,orbit.front+orbit.side-retreat+MEM32(sp-48));
    view_store(g_ecx+4,offset.height);
    retreat=fc_fixed_product(MEM32(sp-12),MEM32(sp+24));
    g_edx=retreat&0xffff0000u;
    g_eax=MEM32(sp-40);
    uint32_t lateral=g_esi-retreat-g_edi;
    player_add(lateral,g_eax);
    view_store(g_ecx+8,lateral+g_eax);
    g_edi=MEM32(sp-60);
    g_esi=MEM32(sp-56);
    g_ebx=MEM32(sp-52);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_viewplace(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    MEM32(sp-16)=g_esi;
    for (unsigned i=0;i<2;++i) {
        uint32_t out=sim_word(PC_VIEW)+i*PC_VIEW_EYE;
        view_store(out,sim_word(g_eax));
        g_esi=sim_word(g_eax+4);
        view_store(out+4,g_esi);
        g_ecx=sim_word(g_eax+8);
        view_store(out+8,g_ecx);
    }
    MEM32(sp-20)=g_edx=sp-12;
    MEM32(sp-24)=g_eax;
    g_eax=sim_word(PC_VIEW);
    player_add(g_eax,PC_VIEW_MATRIX);
    MEM32(sp-28)=(g_eax+=PC_VIEW_MATRIX);
    sim_call(0x43471a,FC_ENTRY(fc_guest_transform_one),sp-32,3);
    MEM32(sp-8)=0u-MEM32(sp-8);
    g_ecx=sim_word(PC_VIEW)+PC_VIEW_MATRIX+36;
    g_eax=0u-MEM32(sp-12);
    MEM32(sp-4)=0u-MEM32(sp-4);
    g_esi=MEM32(sp-16);
    view_store(g_ecx,g_eax);
    g_edx=MEM32(sp-8);
    view_store(g_ecx+4,g_edx);
    g_eax=MEM32(sp-4);
    view_store(g_ecx+8,g_eax);
    player_add(sp-12,12);
    g_esp=sp+4;
}

void fc_guest_vieworient(void) {
    uint32_t sp=g_esp;
    g_eax=sim_word(PC_VIEW);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    player_add(g_eax,0x58);
    MEM32(sp-16)=(g_eax+=0x58);
    MEM32(sp-20)=g_esi=MEM32(sp+12);
    MEM32(sp-24)=g_edi=MEM32(sp+8);
    MEM32(sp-28)=g_ebx=MEM32(sp+4);
    sim_call(0x43477b,FC_ENTRY(fc_guest_worldbasis),sp-32,4);
    g_eax=sim_word(PC_VIEW);
    player_add(g_eax,0x58);
    MEM32(sp-16)=g_ecx=g_eax+PC_VIEW_MATRIX;
    MEM32(sp-20)=(g_eax+=0x58);
    sim_call(0x434790,FC_ENTRY(fc_guest_invert_pose),sp-24,2);
    g_edx=sim_word(PC_VIEW);
    view_store(g_edx+24,g_esi);
    g_eax=sim_word(PC_VIEW);
    view_store(g_eax+28,g_edi);
    g_ecx=sim_word(PC_VIEW);
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    view_store(g_ecx+32,g_ebx);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Camera presets can be sampled without changing the displayed view.
 * Publish orientation and position only for a committed preset. */
void fc_guest_viewpublish(void) {
    uint32_t sp=g_esp;
    MEM32(sp-16)=g_ebx;
    MEM32(sp-20)=g_esi;
    MEM32(sp-24)=g_edi;
    g_edi=MEM32(sp+4);
    g_ebx=MEM32(sp+12);
    g_esi=0x48c2a8u+20*MEM32(sp+8);
    uint32_t yaw=sim_i16(g_edi+0xb0);
    MEM32(sp-12)=sim_word(g_edi+0x5c);
    MEM32(sp-8)=sim_word(g_edi+0x60);
    uint32_t owner=sim_word(g_edi+0xac);
    MEM32(sp-4)=sim_word(g_edi+0x64);
    MEM32(sp-28)=sim_word(owner+0xbc);
    MEM32(sp-32)=sim_i16(owner+0xa8);
    uint32_t height=sim_word(g_esi+4);
    MEM32(sp-36)=g_ebx;
    MEM32(sp-40)=g_esi+8;
    MEM32(sp-44)=height;
    MEM32(sp-48)=sim_i16(g_esi+2);
    g_ecx=sim_i16(g_esi);
    player_add(yaw,g_ecx);
    MEM32(sp-52)=g_edx=yaw+g_ecx;
    MEM32(sp-56)=yaw;
    MEM32(sp-60)=g_eax=sp-12;
    sim_call(0x44612b,FC_ENTRY(fc_guest_viewpoint),sp-64,9);
    g_eax=MEM32(sp+16);
    if (g_eax) {
        g_edx=sim_i16(g_esi);
        g_eax=sim_i16(g_edi+0xb0);
        g_ecx=sim_i16(g_esi+2);
        player_add(g_edx,g_eax);
        MEM32(sp-28)=0;
        MEM32(sp-32)=g_ecx;
        MEM32(sp-36)=(g_edx+=g_eax);
        sim_call(0x44614f,FC_ENTRY(fc_guest_vieworient),sp-40,3);
        MEM32(sp-28)=g_ebx;
        sim_call(0x446158,FC_ENTRY(fc_guest_viewplace),sp-32,1);
    }
    g_edi=MEM32(sp-24);
    g_esi=MEM32(sp-20);
    g_ebx=MEM32(sp-16);
    player_add(sp-12,12);
    g_esp=sp+4;
}

/* Shorten the tested line above the level ceiling by repeatedly
 * halving its far end. A boundary hit also needs the reverse test. */
void fc_guest_viewblocked(void) {
    uint32_t sp=g_esp;
    MEM32(sp-40)=g_ebx;
    MEM32(sp-44)=g_ebp;
    MEM32(sp-48)=g_esi;
    MEM32(sp-52)=g_edi;
    uint32_t src=MEM32(sp+4),dst=MEM32(sp+8);
    MEM32(sp-24)=g_edi=sim_word(src);
    MEM32(sp-20)=g_esi=sim_word(src+4);
    MEM32(sp-16)=g_ebx=sim_word(src+8);
    MEM32(sp-36)=sim_word(dst);
    MEM32(sp-32)=sim_word(dst+4);
    MEM32(sp-28)=g_ebp=sim_word(dst+8);
    player_sub(g_esi,0x8000);
    if ((int32_t)g_esi<0x8000) {
        for (;;) {
            uint32_t mid=fc_shift_signed(MEM32(sp-32)+g_esi,1);
            player_sub(mid,0x8000);
            if ((int32_t)mid<=0x8000) break;
            MEM32(sp-36)=fc_shift_signed(MEM32(sp-36)+g_edi,1);
            MEM32(sp-32)=mid;
            MEM32(sp-28)=fc_shift_signed(MEM32(sp-28)+g_ebx,1);
        }
    }
    MEM32(sp-56)=1;
    MEM32(sp-60)=0;
    MEM32(sp-64)=g_edx=sp-12;
    MEM32(sp-68)=g_eax=sp-24;
    MEM32(sp-72)=g_ecx=sp-36;
    sim_call(0x445e78,FC_ENTRY(fc_guest_gridwalk),sp-76,5);
    if (g_eax&0x8000) {
        player_flags(FK_NARROW(FK_TEST,24),(g_eax&0xff00)<<16,0x80000000u,0);
        MEM32(sp-56)=1;
        MEM32(sp-60)=0;
        MEM32(sp-64)=0;
        MEM32(sp-68)=g_edx=sp-12;
        MEM32(sp-72)=g_eax=sp-24;
        sim_call(0x445e95,FC_ENTRY(fc_guest_gridwalk),sp-76,5);
        if (g_eax&0x8000) g_eax=0;
    }
    g_edi=MEM32(sp-52);
    g_esi=MEM32(sp-48);
    g_ebp=MEM32(sp-44);
    g_ebx=MEM32(sp-40);
    player_add(sp-36,36);
    g_esp=sp+4;
}

/* One random start, followed by up to eight consecutive presets. */
void fc_guest_viewchoose(void) {
    uint32_t sp=g_esp;
    MEM32(sp-28)=g_ebx;
    MEM32(sp-32)=g_esi;
    MEM32(sp-36)=g_edi;
    player_sub(sp,24);
    sim_call(0x446176,FC_ENTRY(fc_guest_rng_draw_primary),sp-40,0);
    g_edi=MEM32(sp+4);
    g_esi=g_eax&7;
    player_add(g_esi,9);
    g_esi+=9;
    MEM32(sp-24)=sim_word(g_edi+0x5c);
    MEM32(sp-20)=g_edx=sim_word(g_edi+0x60);
    MEM32(sp-16)=g_eax=sim_word(g_edi+0x64);
    for (g_ebx=8;g_ebx;) {
        MEM32(sp-40)=0;
        MEM32(sp-44)=g_ecx=sp-12;
        MEM32(sp-48)=g_esi;
        MEM32(sp-52)=g_edi;
        sim_call(0x4461ac,FC_ENTRY(fc_guest_viewpublish),sp-56,4);
        MEM32(sp-40)=g_edx=sp-12;
        MEM32(sp-44)=g_eax=sp-24;
        sim_call(0x4461be,FC_ENTRY(fc_guest_viewblocked),sp-48,2);
        if (!g_eax) break;
        if (++g_esi>=17) g_esi=9;
        player_test(--g_ebx);
    }
    g_eax=g_ebx?g_esi:0xffffffffu;
    g_edi=MEM32(sp-36);
    g_esi=MEM32(sp-32);
    g_ebx=MEM32(sp-28);
    player_add(sp-24,24);
    g_esp=sp+4;
}

static inline void view_byte(uint32_t p,uint32_t v) { sim_write(p,v,1); }

static void view_mode(uint32_t s) {
    g_eax=sim_word(g_edi+0xac);
    g_edx=sim_word(g_eax+0x30);
    g_ecx=g_eax+0x44;
    MEM32(s-4)=g_ecx;
    MEM32(s-8)=g_edx;
    sim_call(0x4456b9,FC_ENTRY(fc_guest_action_sample),s-12,2);
    g_esi=sim_word(g_edi+0xac);
    int manual=!sim_word(g_esi+0x48) && !sim_read(g_esi+0x310,1);
    fc_camera_options options=fc_camera_defaults();
    if (manual) {
        uint32_t previous=sim_read(g_esi+0xa4,1);
#ifdef FC_DESKTOP_PLAYER
        if (fc_camera_custom_controls()) options=fc_camera_for_player(MEM8(g_esi+PC_PLAYER_INDEX));
#endif
        /* Preserve the original wrap through 7 for the complete list. */
        uint32_t next=options.cycle==FC_CAMERA_ALL ? (uint8_t)(previous+1)
                                                 : fc_camera_next(options,previous);
        view_byte(g_esi+0xa4,next);
        if (next==FC_CAMERA_COUNT) view_byte(g_esi+0xa4,0);
        view_byte(g_esi+0xa7,1);
        view_byte(g_esi+0xa6,1);
        view_half(g_esi+0xaa,0);
        view_half(g_esi+0xae,900);
    }
    uint32_t mode=sim_read(g_esi+0xa4,1);
    /* The two restricted views require an eligible camera region. */
    if (mode==5 || mode==6) {
        player_flags(FK_NARROW(FK_CMP,24),mode<<24,mode<<24,0);
        MEM32(s-4)=g_eax=sim_word(g_edi+0x68);
        MEM32(s-8)=g_ecx=g_edi+0x50;
        sim_call(0x445729,FC_ENTRY(fc_guest_viewregion),s-12,2);
        if (!g_eax) {
#ifdef FC_DESKTOP_PLAYER
            if (!manual && fc_camera_custom_controls())
                options=fc_camera_for_player(MEM8(g_esi+PC_PLAYER_INDEX));
#endif
            view_byte(g_esi+0xa4,fc_camera_outside(options));
        }
    }
    g_ebp=sim_read(g_esi+0xa4,1);
#ifdef FC_DESKTOP_PLAYER
    /* A press can confirm a view that a script already selected. Ignore
       the results board's dismissal input and the Standard fallback when
       the list contains only unavailable Crowd Control cameras. */
    if (manual && options.start==FC_CAMERA_REMEMBER && g_ebp!=options.last &&
        g_ebp<FC_CAMERA_COUNT && (options.cycle&(1u<<g_ebp)) && MEM32(PC_PHASE)==FC_PHASE_PLAY)
        fc_camera_remember(MEM8(g_esi+PC_PLAYER_INDEX),g_ebp);
#endif
}

static void view_anchor(uint32_t s) {
    MEM32(s+40)=sim_word(g_edi+0x50);
    MEM32(s+44)=sim_word(g_edi+0x54);
    g_ebx=sim_i16(g_edi+0xb0);
    MEM32(s+48)=sim_word(g_edi+0x58);
    MEM32(s+52)=sim_word(g_edi+0x5c);
    g_edx=MEM32(s+88);
    MEM32(s+56)=sim_word(g_edi+0x60);
    g_eax=MEM32(s+84);
    MEM32(s+60)=g_ecx=sim_word(g_edi+0x64);
    MEM32(s-4)=g_edx;
    MEM32(s-8)=g_eax;
    MEM32(s-12)=g_edi;
    MEM32(s+80)=g_ebx;
    player_test(0);
    sim_call(0x445789,FC_ENTRY(fc_guest_camera_height),s-16,3);
    MEM32(s+44)=g_eax;
    if (sim_read(g_esi+0xa0,2)) view_byte(g_esi+0x311,17);
    else if (sim_read(g_esi+0xc0,1) && sim_word((g_ecx=sim_word(0x511f80))+0x5c)!=1) {
        if (!sim_read(g_esi+0x311,1)) {
            g_eax=fc_frame_low8(g_eax,0);
            player_flags(FK_NARROW(FK_TEST,24),0,0,0);
            MEM32(s-4)=g_edi;
            sim_call(0x4457c9,FC_ENTRY(fc_guest_viewchoose),s-8,1);
            view_byte(g_esi+0x311,g_eax);
        }
    } else if (sim_read(g_esi+0x311,1)) view_byte(g_esi+0x311,0);

    g_eax=sim_word(PC_ACTIVATION_CENTER);
    if (g_eax) {
        g_ebp=sim_i8(g_eax+PC_CENTER_PRESET)-1;
        MEM32(s+80)=g_ebx=sim_i16(g_eax+0xee);
        player_add(g_eax,0x50);
        g_eax+=0x50;
        MEM32(s+16)=0;
        for (unsigned i=0;i<24;i+=4) MEM32(s+40+i)=sim_word(g_eax+i%12);
    } else {
        player_test(0);
        MEM32(s+16)=g_eax=sim_i8(g_esi+0x311);
    }
    MEM32(s-4)=g_edx=sim_i8(g_esi+0xac);
    MEM32(s+24)=g_ecx=sim_word(PC_VIEW);
    sim_call(0x44585e,FC_ENTRY(fc_guest_viewselect),s-8,1);
}

static uint32_t view_clock(uint32_t s) {
    uint32_t flags=sim_word(0x48c46c+8*g_ebp);
    g_edi=sim_word(0x48c468+8*g_ebp);
    uint32_t delta=MEM32(s+84);
    uint32_t t=sim_read(g_esi+0xa8,2);
    view_half(g_esi+0xa8,flags&9?t+delta:t-delta);
    int32_t value=(int32_t)sim_i16(g_esi+0xa8);
    if (flags&9) {
        int32_t limit=flags&1?256:300;
        if (value>limit) view_half(g_esi+0xa8,(uint32_t)limit);
    } else if (value<0) view_half(g_esi+0xa8,0);
    uint32_t wait=sim_i16(g_esi+0xae);
    if ((int32_t)wait>0) view_half(g_esi+0xae,wait-delta);
    if (flags&2) MEM32(s+80)=g_ebx=0u-1024;
    return flags;
}

static uint32_t view_sample(uint32_t s,unsigned trial) {
    uint32_t preset,position,rise;
    if (!trial) {
        uint32_t index=sim_i8(g_esi+0xa6);
        preset=sim_i8(g_edi+index);
        position=sim_word(g_esi+0xbc);
        rise=sim_i16(g_esi+0xa8);
    } else if (trial==1) {
        preset=sim_i8(g_edi+1);
        rise=sim_i16(g_esi+0xa8);
        position=sim_word(g_esi+0xbc);
    } else {
        uint32_t index=sim_i8(g_esi+0xa7);
        position=sim_word(g_esi+0xbc);
        preset=sim_i8(g_edi+index);
        rise=sim_i16(g_esi+0xa8);
    }
    uint32_t entry=0x48c2a8+20*preset;
    MEM32(s-4)=position;
    MEM32(s-8)=rise;
    MEM32(s-12)=s+28;
    MEM32(s-16)=entry+8;
    MEM32(s-20)=sim_word(entry+4);
    MEM32(s-24)=g_edx=sim_i16(entry+2);
    g_eax=sim_i16(entry);
    player_add(g_eax,g_ebx);
    MEM32(s-28)=(g_eax+=g_ebx);
    MEM32(s-32)=g_ebx;
    MEM32(s-36)=g_ecx=s+40;
    sim_call(!trial?0x445970:trial==1?0x445a10:0x445aa6,FC_ENTRY(fc_guest_viewpoint),s-40,9);
    MEM32(s-4)=g_edx=s+28;
    MEM32(s-8)=g_eax=s+52;
    sim_call(!trial?0x445982:trial==1?0x445a22:0x445ab8,FC_ENTRY(fc_guest_viewblocked),s-12,2);
    return g_eax;
}

/* Probe the active preset, retry the preferred one after the delay
 * and only then cycle the alternate list. Keep the retry timer signed. */
static void view_retry(uint32_t s) {
    g_ebp=view_sample(s,0);
    if (!g_ebp && sim_read(g_esi+0xa6,1)==1) {
        view_half(g_esi+0xaa,0);
        return;
    }
    uint32_t elapsed=sim_read(g_esi+0xaa,2)+MEM32(s+84);
    view_half(g_esi+0xaa,elapsed);
    if ((int32_t)sim_i16(g_esi+0xaa)<=120) return;
    uint32_t index=sim_read(g_esi+0xa6,1);
    view_half(g_esi+0xaa,0);
    if (index!=1 && !view_sample(s,1)) {
        view_byte(g_esi+0xa6,1);
        view_byte(g_esi+0xa7,1);
        g_ebp=0;
    }
    if (!g_ebp) return;
    uint32_t next=(uint8_t)(sim_read(g_esi+0xa7,1)+1);
    view_byte(g_esi+0xa7,next);
    if ((int32_t)sim_i8(g_edi+(uint32_t)(int8_t)next)<0) view_byte(g_esi+0xa7,2);
    if (!view_sample(s,2)) view_byte(g_esi+0xa6,sim_read(g_esi+0xa7,1));
    else view_half(g_esi+0xaa,120);
}

static void view_finish(uint32_t s) {
    g_ecx=MEM32(s+24);
    view_store(PC_VIEW,g_ecx);
    g_edi=MEM32(s);
    g_esi=MEM32(s+4);
    g_ebp=MEM32(s+8);
    g_ebx=MEM32(s+12);
    player_add(s+16,60);
    g_esp=s+80;
}

static void view_publish_position(uint32_t s) {
    MEM32(s-4)=g_eax=s+28;
    sim_call(0x445dd2,FC_ENTRY(fc_guest_viewplace),s-8,1);
    view_finish(s);
}

static void view_noise(uint32_t s) {
    uint32_t kick=sim_read(g_esi+0xd0,2);
    g_eax=fc_frame_low16(g_eax,kick);
    fc_frame_test_value16(g_eax);
    if (!kick) return;
    g_eax=(uint32_t)(int16_t)kick;
    player_sub(g_eax,255);
    if ((int32_t)g_eax>255) g_eax=255;
    MEM32(s-4)=g_eax;
    sim_call(0x445d33,FC_ENTRY(fc_guest_exponent),s-8,1);
    g_ecx=g_eax;
    g_edi=1u<<(g_ecx&31);
    g_ebp=g_edi-1;
    for (unsigned i=0;i<2;++i) {
        sim_call(i?0x445d7a:0x445d47,FC_ENTRY(fc_guest_rng_draw_primary),s-4,0);
        if (!i) g_edi=(uint32_t)((int32_t)g_edi/2);
        uint32_t noise=((g_eax&g_ebp)-g_edi)<<3;
        MEM32(s-4)=g_edx=s+28;
        MEM32(s-8)=noise;
        g_eax=sim_word(PC_VIEW);
        uint32_t channel=i?0x58:0x64;
        player_add(g_eax,channel);
        MEM32(s-12)=(g_eax+=channel);
        MEM32(s-16)=g_ecx=s+28;
        sim_call(i?0x445d9a:0x445d72,FC_ENTRY(fc_guest_advance),s-20,4);
    }
    g_eax=fc_frame_low16(g_eax,sim_read(g_esi+0xd0,2));
    fc_frame_test_value16(g_eax);
    if ((int16_t)g_eax>0) {
        g_ecx=MEM32(s+84);
        g_edx=(uint32_t)(int16_t)g_eax;
        player_sub(g_edx,g_ecx);
        if ((int32_t)g_edx>(int32_t)g_ecx) {
            player_sub(g_eax,g_ecx);
            g_eax-=g_ecx;
            view_half(g_esi+0xd0,g_eax);
        } else view_half(g_esi+0xd0,0);
    }
}

static void view_present(uint32_t s) {
    uint32_t fade=sim_i16(g_esi+0xa8);
    MEM32(s-4)=sim_word(g_esi+0xbc);
    MEM32(s-8)=fade;
    MEM32(s-12)=s+28;
    MEM32(s-16)=g_ebx;
    MEM32(s-20)=g_eax=MEM32(s+20);
    MEM32(s-24)=g_ebp;
    MEM32(s-28)=g_edi;
    MEM32(s-32)=g_ecx=MEM32(s+80);
    MEM32(s-36)=g_edx=s+40;
    sim_call(0x445cd8,FC_ENTRY(fc_guest_viewpoint),s-40,9);
    MEM32(s-4)=0;
    MEM32(s-8)=g_ebp;
    MEM32(s-12)=g_edi;
    sim_call(0x445ce4,FC_ENTRY(fc_guest_vieworient),s-16,3);
    fade=sim_i16(g_esi+0xa8);
    g_edx=sim_word(PC_VIEW)+0x70;
    g_ecx=fade<<7;
    player_shift(g_ecx,(fade>>25)&1);
    MEM32(s-4)=g_eax=s+28;
    MEM32(s-8)=g_ecx;
    MEM32(s-12)=g_edx;
    MEM32(s-16)=s+28;
    sim_call(0x445d0b,FC_ENTRY(fc_guest_advance),s-20,4);
    view_noise(s);
    view_publish_position(s);
}

static void view_chase(uint32_t s) {
    MEM32(s-4)=g_ebp;
    sim_call(0x445bf5,FC_ENTRY(fc_guest_camera_pitch),s-8,1);
    g_ebx=g_esi+0xb0;
    uint32_t x=sim_word(g_ebx);
    MEM32(s+20)=g_eax;
    uint32_t offset=MEM32(s+16)+8;
    MEM32(s+88)=offset;
    MEM32(s+64)=sim_word(offset)-x;
    uint32_t y=sim_word(offset+4);
    MEM32(s+68)=g_edx=y-sim_word(g_esi+0xb4);
    g_eax=sim_word(offset+8);
    uint32_t z=sim_word(g_esi+0xb8);
    player_sub(g_eax,z);
    MEM32(s+72)=(g_eax-=z);
    MEM32(s-4)=g_ecx=s+64;
    sim_call(0x445c45,FC_ENTRY(fc_guest_guidance),s-8,1);
    g_ecx=fc_shift_signed((5*MEM32(s+84))<<8,4);
    player_sub(g_eax,g_ecx);
    if ((int32_t)g_eax<(int32_t)g_ecx) {
        for (unsigned i=0;i<12;i+=4) view_store(g_ebx+i,sim_word(offset+i));
    } else {
        MEM32(s-4)=g_edx=s+64;
        MEM32(s-8)=g_ecx;
        sim_call(0x445c7c,FC_ENTRY(fc_guest_scale_xyz),s-12,2);
        x=sim_word(g_ebx);
        y=sim_word(g_esi+0xb4);
        z=sim_word(g_esi+0xb8);
        view_store(g_ebx,x+MEM32(s+64));
        view_store(g_esi+0xb4,y+MEM32(s+68));
        player_add(z,MEM32(s+72));
        view_store(g_esi+0xb8,z+MEM32(s+72));
    }
    view_present(s);
}

static void view_turn_yaw(uint32_t s) {
    g_eax=fc_shift_signed(MEM32(s+84)<<10,8);
    int forward=(int32_t)g_edi>(int32_t)g_ecx;
    g_edx=forward?g_edi-g_ecx:g_ecx-g_edi;
    player_sub(g_edx,g_eax);
    if ((int32_t)g_edx>(int32_t)g_eax) {
        if (forward) g_edi=g_ecx+g_eax;
        else {
            player_sub(g_ecx,g_eax);
            g_ecx-=g_eax;
            g_edi=g_ecx;
        }
    }
    view_chase(s);
}

static void view_wrap_yaw(uint32_t s) {
    g_edi&=4095;
    if (g_edi>=2048) g_edi-=4096;
    g_ebx=sim_word(g_edx+32)&4095;
    view_store(g_edx+32,g_ebx);
    uint32_t view=sim_word(PC_VIEW);
    uint32_t raw=sim_word(view+32);
    view_store(view+32,(int32_t)raw>=2048?raw-4096:raw);
    g_ecx=sim_word(sim_word(PC_VIEW)+32);
    uint32_t delta=g_ecx-g_edi;
    g_ebx=delta>>31?0u-delta:delta;
    if ((int32_t)g_ebx>=2048) g_edi+=(int32_t)delta>0?4096u:0u-4096;
    view_turn_yaw(s);
}

static void view_turn_pitch(uint32_t s) {
    uint32_t index=sim_i8(g_esi+0xa6);
    uint32_t entry=0x48c2a8u+20*sim_i8(g_edi+index);
    MEM32(s-4)=MEM32(s+88);
    g_ebp=entry;
    g_edx=sim_i16(entry);
    g_eax=sim_word(PC_VIEW);
    player_add(g_edx,g_ebx);
    MEM32(s+16)=entry;
    g_ecx=sim_word(g_eax+32);
    MEM32(s-8)=(g_edx+=g_ebx);
    MEM32(s-12)=g_ecx;
    sim_call(0x445b0d,FC_ENTRY(fc_guest_camera_angle),s-16,3);
    g_edi=g_eax;
    g_ecx=sim_word(PC_VIEW);
    g_eax=sim_i16(entry+2);
    MEM32(s-4)=MEM32(s+88);
    MEM32(s-8)=g_eax;
    MEM32(s-12)=g_edx=sim_word(g_ecx+28);
    sim_call(0x445b2b,FC_ENTRY(fc_guest_camera_angle),s-16,3);
    g_edx=sim_word(PC_VIEW);
    g_ebp=g_eax;
    uint32_t prior=sim_word(g_edx+28);
    uint32_t limit=fc_shift_signed(MEM32(s+84)<<9,8);
    int forward=(int32_t)g_ebp>(int32_t)prior;
    uint32_t distance=forward?g_ebp-prior:prior-g_ebp;
    if ((int32_t)distance>(int32_t)limit) g_ebp=forward?prior+limit:prior-limit;
    view_wrap_yaw(s);
}

void fc_guest_viewupdate(void) {
    uint32_t s=g_esp-76;
    player_sub(g_esp,60);
    MEM32(s+12)=g_ebx;
    MEM32(s+8)=g_ebp;
    MEM32(s+4)=g_esi;
    MEM32(s)=g_edi;
    g_edi=MEM32(s+80);
    view_mode(s);
    view_anchor(s);
    g_eax=MEM32(s+16);
    if ((int32_t)g_eax>0) {
        player_test(g_eax);
        MEM32(s-4)=1;
        MEM32(s-8)=g_ecx=s+28;
        MEM32(s-12)=g_eax;
        MEM32(s-16)=g_edi;
        sim_call(0x445877,FC_ENTRY(fc_guest_viewpublish),s-20,4);
        view_finish(s);
        return;
    }
    if (view_clock(s)&4) view_retry(s);
    view_turn_pitch(s);
}
void fc_guest_resume_viewupdate_0(void) { view_turn_pitch(g_esp); }
void fc_guest_resume_viewupdate_1(void) { view_wrap_yaw(g_esp); }
void fc_guest_resume_viewupdate_2(void) { view_turn_yaw(g_esp); }
void fc_guest_resume_viewupdate_3(void) { view_chase(g_esp); }
void fc_guest_resume_viewupdate_4(void) { view_present(g_esp); }
void fc_guest_resume_viewupdate_5(void) { view_publish_position(g_esp); }
