/* Bind line effects to the guest camera, clipping and primitive queue. */
#include "native_strand.h"
#include "rewrite_strand_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "math/native_vector.h"
#include "core/abi/rewrite_mesh_frame.h"

#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/local_lights.h"
#include "rendering/scene.h"

/* PC packets are in camera-local quarter pixels. The stock quad test
   admits some packets wholly outside a split view. A thin line must
   also survive the original pixel rounding used by the HD scene. */
static int beam_visible(uint32_t packet,unsigned count) {
    int width=MEM8(PC_SPLIT)?1280:2560,margin=fc_scene_wide();
    unsigned outside=15;
    for (unsigned i=0;i<count;i++) {
        int x=(int16_t)MEM16(fc_draw_x(packet,i)),y=(int16_t)MEM16(fc_draw_y(packet,i));
        outside&=(x < -margin) | ((x>=width+margin)<<1) | ((y<0)<<2) | ((y>=1920)<<3);
    }
    if (outside) return 0;
    if (count==2)
        return (MEM16(fc_draw_x(packet,0))>>2)!=(MEM16(fc_draw_x(packet,1))>>2) &&
               (MEM16(fc_draw_y(packet,0))>>2)!=(MEM16(fc_draw_y(packet,1))>>2);
    return 1;
}

static struct fc_light_position beam_midpoint(uint32_t start) {
    struct fc_light_position a=fc_light_position_at(start),b=fc_light_position_at(start+12);
    return (struct fc_light_position){((int64_t)a.x+b.x)/2,((int64_t)a.y+b.y)/2,
                                      ((int64_t)a.z+b.z)/2};
}
#endif

void fc_guest_lineinit(void) {
    uint32_t sp=g_esp,s=sp-28;
    fc_frame_save(s+16);
    g_esi=MEM32(sp+24);
    uint32_t dest=MEM32(sp+28);
    uint32_t x=mesh_word(dest);
    uint32_t origin=mesh_word(g_esi);
    g_ebp=mesh_word(g_esi+8);
    uint32_t y=mesh_word(dest+4);
    g_eax=mesh_word(dest+8)-g_ebp;
    MEM32(s+16)=x-origin;
    uint32_t start_y=mesh_word(g_esi+4);
    player_sub(y,start_y);
    MEM32(s+20)=g_edx=y-start_y;
    MEM32(s+24)=g_eax;
    MEM32(s-4)=g_ecx=s+16;
    mesh_call(0x43c196,FC_ENTRY(fc_guest_guidance),s-8,1);

    uint32_t p=g_ecx=MEM32(sp+4);
    uint32_t span=MEM32(sp+8),speed=MEM32(sp+16),direction[3];
    for (unsigned i=0;i<3;i++) {
        direction[i]=(uint32_t)(int16_t)(MEM32(s+16+4*i)>>4);
        mesh_store16(p+52+2*i,fc_shift_signed(span*direction[i],12));
    }
    MEM32(sp+28)=direction[0];
    mesh_store16(p+60,fc_line_duration(g_eax,span,speed));
    mesh_store(p+4,mesh_word(g_esi));
    mesh_store(p+8,mesh_word(g_esi+4));
    uint32_t z=mesh_word(g_esi+8);
    mesh_store16(p+58,0);
    mesh_store16(p+62,0x8000);
    mesh_store(p+12,z);
    for (unsigned i=0;i<3;++i) {
        uint32_t v=fc_line_velocity(speed,direction[i]);
        mesh_store(p+40+i*4,v);
        if (i==1) g_eax=fc_frame_low16(v,MEM16(sp+12));
    }
    mesh_store(p+64,g_edx=MEM32(sp+20));
    mesh_store16(p+68,g_eax);
    fc_frame_return(s+16);
    player_add(sp-12,12);
    g_esp=sp+4;
}

void fc_guest_linefade(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    g_ecx=fc_frame_low16(g_ecx,mesh_half(g_eax+62));
    if (g_ecx&0x8000) {
        g_ecx&=0x7fff;
        mesh_store16(g_eax+62,g_ecx);
    } else {
        g_ecx=fc_frame_low16(g_ecx,MEM16(sp+8));
        mesh_store16(g_eax+58,mesh_half(g_eax+58)+g_ecx);
    }
    g_ecx=fc_frame_low16(g_ecx,mesh_half(g_eax+58));
    if ((uint16_t)g_ecx>=mesh_half(g_eax+60)) {
        g_eax=fc_frame_low8(g_eax,0);
        player_flags(FK_NARROW(FK_TEST,24),0,0,0);
    } else {
        unsigned elapsed=(uint16_t)g_ecx;
        uint32_t speed=mesh_word(g_eax+40);
        for (unsigned i=0;i<3;++i) {
            g_ecx=mesh_word(g_eax+4+4*i)+fc_shift_signed(speed*elapsed,4);
            uint32_t span=mesh_i16(g_eax+52+2*i)<<4;
            mesh_store(g_eax+16+4*i,g_ecx);
            g_edx=g_ecx+span;
            if (i<2) speed=mesh_word(g_eax+44+4*i);
            mesh_store(g_eax+28+4*i,g_edx);
            if (i==2) player_add(span,g_ecx);
        }
        g_eax=fc_frame_low8(g_eax,1);
    }
    g_esp=sp+4;
}

void fc_guest_linepacket(void) {
    uint32_t sp=g_esp;
    g_eax=mesh_word(FC_DRAW_CURSOR);
    uint32_t y=mesh_color(sp+6);
    mesh_store(FC_DRAW_CURSOR,g_eax+FC_DRAW_PACKET_BYTES);
    MEM32(sp-4)=g_esi;
    uint32_t x=MEM32(sp+4),x1=MEM32(sp+12),y1=mesh_color(sp+14);
    uint32_t dx=MEM32(sp+20),dy=MEM32(sp+24);
    mesh_store16(g_eax+40,x);
    mesh_store16(g_eax+44,x+dx);
    mesh_store16(g_eax+42,y);
    mesh_store16(g_eax+46,y+dy);
    mesh_store16(g_eax+52,x1);
    mesh_store16(g_eax+48,x1+dx);
    mesh_store16(g_eax+50,y1+dy);
    g_edx=MEM32(sp+32);
    mesh_store(g_eax+24,MEM32(sp+28));
    player_test(0);
    mesh_store(g_eax+32,0);
    mesh_store(g_eax+28,0);
    g_ecx=(uint32_t)(int16_t)MEM16(sp+36);
    mesh_store16(g_eax+54,y1);
    mesh_store8(g_eax+4,0x5c);
    mesh_store8(g_eax+6,2);
    mesh_store(g_eax+36,g_edx);
    mesh_store8(g_eax+5,7);
    mesh_store(g_eax,g_ecx);
    g_esp=sp+4;
}

static int line_in_range(uint32_t s) {
    g_ebx=MEM32(s+80);
    g_esi=MEM32(s+76);
    uint32_t y=mesh_word(g_ebx+4),x=mesh_word(g_ebx);
    MEM32(s+24)=mesh_word(g_esi+16)-x;
    MEM32(s+28)=g_ecx=mesh_word(g_esi+20)-y;
    g_edi=g_esi+20;
    uint32_t z=mesh_word(g_ebx+8),p=mesh_word(g_esi+24);
    player_sub(p,z);
    MEM32(s+32)=g_edx=p-z;
    MEM32(s-4)=g_eax=s+24;
    mesh_call(0x43c3ea,FC_ENTRY(fc_guest_length),s-8,1);
    if ((int32_t)g_eax<0x20000) return 1;
    x=mesh_word(g_esi+28);
    MEM32(s+24)=x-mesh_word(g_ebx);
    y=mesh_word(g_ebx+4);
    g_ebp=mesh_word(g_ebx+8);
    MEM32(s+28)=g_edx=mesh_word(g_esi+32)-y;
    p=mesh_word(g_esi+36);
    player_sub(p,g_ebp);
    MEM32(s+32)=g_eax=p-g_ebp;
    MEM32(s-4)=g_ecx=s+24;
    mesh_call(0x43c421,FC_ENTRY(fc_guest_length),s-8,1);
    return (int32_t)g_eax<0x20000;
}

static int line_project(uint32_t s) {
    uint32_t camera=mesh_word(PC_VIEW);
    uint32_t x=mesh_word(g_edi-4);
    uint32_t y=mesh_word(g_edi);
    g_ebp=mesh_word(camera+PC_VIEW_EYE);
    MEM32(s+24)=x-g_ebp;
    MEM32(s+28)=y-mesh_word(camera+PC_VIEW_EYE+4);
    uint32_t z=mesh_word(g_edi+4);
    uint32_t shift=mesh_word(camera+PC_VIEW_EYE+8);
    MEM32(s+32)=z-shift;
    player_sub(z,shift);
    MEM32(s-4)=1;
    MEM32(s-8)=g_ecx=s+36;
    MEM32(s-12)=g_edx=s+24;
    MEM32(s-16)=g_eax=camera+PC_VIEW_MATRIX;
    mesh_call(0x43c472,FC_ENTRY(fc_guest_transform_many),s-20,4);
    uint32_t depth=MEM32(s+44);
    g_ecx=fc_shift_signed(MEM32(s+40),4);
    g_edx=fc_shift_signed(depth,4);
    player_shift(g_edx,(depth>>3)&1);
    mesh_store16(g_esi,MEM32(s+36)>>4);
    mesh_store16(g_esi+2,g_ecx);
    mesh_store16(g_esi+4,g_edx);
    MEM32(s-4)=1;
    MEM32(s-8)=g_eax=s+80;
    MEM32(s-12)=g_esi;
    mesh_call(0x43c4a2,FC_ENTRY(fc_guest_projectpoints),s-16,3);
    g_eax=fc_frame_low8(g_eax,MEM8(s+80));
    return (uint8_t)g_eax==0xc0;
}

static void line_half(uint32_t s,unsigned end,unsigned flip,uint32_t site) {
    uint32_t a=s+(end?64:48);
    uint32_t mid=MEM32(s+56);
    MEM32(s-4)=g_ebx;
    MEM32(s-8)=g_ebp;
    MEM32(s-12)=g_edi;
    MEM32(s-16)=flip?0-MEM32(s+16):MEM32(s+16);
    MEM32(s-20)=flip?0-g_esi:g_esi;
    MEM32(s-24)=MEM32(s+60);
    MEM32(s-28)=mid;
    MEM32(s-32)=MEM32(a+4);
    MEM32(s-36)=MEM32(a);
    if (!end && flip) {
        MEM32(s+20)=0-g_esi;
        MEM32(s+76)=0-MEM32(s+16);
        player_sub(0,g_esi);
        g_edx=mid;
        g_eax=MEM32(a+4);
        g_ecx=MEM32(a);
    } else {
        g_ecx=mid;
        g_edx=MEM32(a+4);
        g_eax=MEM32(a);
    }
    mesh_call(site,FC_ENTRY(fc_guest_linepacket),s-40,9);
}

void fc_guest_linedraw(void) {
    uint32_t s=g_esp-72;
    fc_frame_save(s+16);
    if (!line_in_range(s)) goto done;
    g_esi=s+48;
    for (g_ebx=0;g_ebx<2;++g_ebx) {
        if (!line_project(s)) goto done;
        g_esi+=16;
        g_edi+=12;
    }
    uint32_t line=MEM32(s+76);
    FcLineGeometry stroke=fc_line_geometry(MEM32(s+48),MEM32(s+64),MEM16(s+52),MEM16(s+68),
                                           (int16_t)mesh_half(line+68));
    MEM32(s+56)=stroke.midpoint;
    MEM32(s+20)=stroke.width;
    MEM32(s+16)=stroke.dx;
    g_ebx=stroke.depth;
    g_esi=stroke.dy;
    uint32_t color=mesh_word(0x4a2aac);
    g_ebp=mesh_word(line+64);
    g_edi=color&0xffffff00u;
    player_flags(FK_TEST,color,0xffffff00u,0);
#ifdef FC_DESKTOP_PLAYER
    uint32_t first=MEM32(FC_DRAW_CURSOR);
#endif
    line_half(s,0,0,0x43c5e7);
    line_half(s,0,1,0x43c61a);
    line_half(s,1,0,0x43c63f);
    line_half(s,1,1,0x43c668);
#ifdef FC_DESKTOP_PLAYER
    /* One travelling pulse, with the live colour on the shared seam. */
    if (MEM32(FC_DRAW_CURSOR)==first+4*FC_DRAW_PACKET_BYTES) {
        for (unsigned i=0;i<4;i++) if (beam_visible(first+i*FC_DRAW_PACKET_BYTES,4)) {
            fc_light_emit(FC_LIGHT_LASER,beam_midpoint(line+16),0,MEM32(fc_draw_colour(first,3)));
            break;
        }
    }
#endif
done:
    fc_frame_return(s+16);
    player_add(s+16,56);
    g_esp=s+76;
}

/* A regeneration can consume the primary stream even if this row never
 * reaches the geometry generator. Keep the two decisions in that order. */
static void strand_regenerate(uint32_t sp) {
    mesh_call(0x43d7b3,FC_ENTRY(fc_guest_rng_draw_primary),sp-16,0);
    uint8_t veto=fc_strand_draw_veto(g_eax);
    if (veto) {
        uint32_t mode=mesh_byte(g_edi+PC_STRAND_FLAGS);
        fc_frame_test8(mode,veto);
        if (mode&veto) return;
    }
    g_ecx=fc_frame_low16(g_ecx,mesh_half(g_edi+PC_STRAND_FLAGS));
    g_eax=fc_frame_low8(g_eax,fc_strand_refresh_row(g_ecx,(uint8_t)g_ebx));
    fc_frame_test_value8(g_eax);
    if (!(uint8_t)g_eax) return;

    g_eax=fc_frame_low8(g_eax,mesh_byte(g_edi+PC_STRAND_REPEATS));
    FcStrandRepeat repeat=fc_strand_repeat(g_ecx,(int8_t)g_eax);
    if (repeat.consumed) {
        g_eax=fc_frame_low8(g_eax,repeat.remaining);
        mesh_store8(g_edi+PC_STRAND_REPEATS,g_eax);
    }
    if (!repeat.generate) {
        g_ecx=repeat.flags;  /* The final repeat also clears the upper half of ECX. */
        mesh_store16(g_edi+PC_STRAND_FLAGS,g_ecx);
        player_test(g_ecx);
        return;
    }
    fc_frame_test_value8(g_eax);
    MEM32(sp-16)=1;
    MEM32(sp-20)=g_esi;
    MEM32(sp-24)=g_edi;
    mesh_call(0x43d7fe,FC_ENTRY(fc_guest_strandadvance),sp-28,3);
}

void fc_guest_strandrow(void) {
    uint32_t sp=g_esp;
    fc_frame_save_ebx_esi_edi(sp);
    g_edi=MEM32(sp+4);
    g_esi=MEM32(sp+8)*PC_STRAND_ROW_BYTES+mesh_word(g_edi+PC_STRAND_ROWS);
    for (int i=2;i>=0;--i) {
        uint32_t address=g_esi+PC_STRAND_ROW_RGB+i;
        uint32_t color=mesh_byte(address);
        if (color) mesh_store8(address,fc_strand_channel(color,MEM32(sp+12+4*i)));
    }
    /* Count only channels with a nonzero decrement and surviving colour.
       Keep the result in BL before regeneration can replace the colours. */
    g_edx=MEM32(sp+12) && mesh_byte(g_esi+PC_STRAND_ROW_RGB);
    g_ecx=MEM32(sp+16) && mesh_byte(g_esi+PC_STRAND_ROW_RGB+1);
    g_eax=MEM32(sp+20) && mesh_byte(g_esi+PC_STRAND_ROW_RGB+2);
    g_eax|=g_ecx|g_edx;
    unsigned flags=mesh_byte(g_edi+PC_STRAND_FLAGS+1);
    fc_frame_test8(flags,FC_STRAND_REGENERATE>>8);
    g_ebx=fc_frame_low8(MEM32(sp+16),g_eax);
    if (flags&(FC_STRAND_REGENERATE>>8)) strand_regenerate(sp);
    g_eax=fc_frame_low8(g_eax,g_ebx);
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Resolving a stale socket can change the visible vector before the
 * opposite endpoint is visited. Fetch both owners again after a call. */
static void strand_position(uint32_t s,int tail) {
    uint32_t matrix;
    if (tail) {
        uint32_t v=mesh_word(g_ebp+PC_STRAND_TAIL)+12;
        g_edx=mesh_word(g_ebp+PC_STRAND_HEAD);
        MEM32(s-8)=MEM32(s-12)=v;
        matrix=mesh_word(g_edx);
        g_eax=matrix+4;
    } else {
        g_eax=mesh_word(g_ebp+PC_STRAND_HEAD);
        matrix=mesh_word(g_eax);
        g_ecx=g_eax+12;
        MEM32(s-8)=MEM32(s-12)=g_ecx;
        g_edx=matrix+4;
    }
    player_add(matrix,4);
    MEM32(s-4)=1;
    MEM32(s-16)=matrix+4;
    mesh_call(tail?0x43d490:0x43d53b,FC_ENTRY(fc_guest_transform_many),s-20,4);
    for (unsigned i=0;i<3;i++) {
        uint32_t first=mesh_word(g_ebp+PC_STRAND_HEAD);
        uint32_t point=tail?mesh_word(g_ebp+PC_STRAND_TAIL):first;
        uint32_t root=mesh_word(first);
        uint32_t dest=point+12+4*i;
        uint32_t offset=root+40+4*i;
        if (i<2) {
            uint32_t v=mesh_word(dest);
            v+=mesh_word(offset);
            if (i==0) g_edi=v;
            else g_esi=v;
            mesh_store(dest,v);
        } else {
            g_edx=mesh_word(offset);
            g_ecx=mesh_word(dest)+g_edx;
            mesh_store(dest,g_ecx);
        }
    }
}

static void strand_endpoint(uint32_t s,int tail) {
    uint32_t slot=g_ebp+(tail?PC_STRAND_TAIL:PC_STRAND_HEAD);
    uint32_t point=g_eax=mesh_word(slot);
    if (!point) return;
    g_ecx=mesh_word(point+4);
    if (!g_ecx) return;
    g_edx=mesh_word(point);
    if (!g_edx) return;
    g_ecx=mesh_word(g_ecx+8);
    g_esi=mesh_word(point+8);
    if (g_ecx==g_esi) return;
    uint32_t selector=mesh_byte(point+24);
    fc_frame_test8(selector,16);
    g_eax=fc_frame_low8(point,selector&16);
    g_ecx=fc_frame_low8(point+12,mesh_byte(point+12));
    MEM32(s-4)=point+12;
    MEM32(s-8)=g_eax;
    MEM32(s-12)=g_ecx;
    MEM32(s-16)=g_edx;
    mesh_call(tail?0x43d46e:0x43d51c,FC_ENTRY(fc_guest_socketselect),s-20,4);
    g_eax=fc_frame_low8(g_eax,mesh_byte(g_ebp+PC_STRAND_FLAGS));
    if (g_eax&FC_STRAND_ATTACHED) strand_position(s,tail);
    if (tail) {
        g_edx=mesh_word(slot);
        mesh_store(g_edx,0);
        g_eax=mesh_word(slot);
        mesh_store(g_eax+4,0);
    } else {
        g_eax=mesh_word(slot);
        mesh_store(g_eax,0);
        g_ecx=mesh_word(slot);
        mesh_store(g_ecx+4,0);
        mesh_store16(g_ebp+PC_STRAND_FLAGS,mesh_half(g_ebp+PC_STRAND_FLAGS)&~FC_STRAND_ATTACHED);
    }
}

static void strand_interior(uint32_t s) {
    g_eax=mesh_word(g_ebp+PC_STRAND_ROWS)+MEM32(s+40);
    MEM32(s+44)=1;
    if ((int16_t)mesh_half(g_eax+PC_STRAND_ROW_SEGMENTS)<=1) return;
    uint32_t point=1;
    do {
        for (unsigned i=0;i<3;i++) {
            uint32_t velocity=mesh_word(g_eax+PC_STRAND_ROW_VELOCITIES)+point*6;
            uint32_t position=mesh_word(g_eax+PC_STRAND_ROW_POINTS)+point*12+4*i;
            uint32_t shift=fc_strand_motion(mesh_i16(velocity+2*i),g_edi);
            mesh_store(position,mesh_word(position)+shift);
        }
        MEM32(s+44)=++point;
    } while ((int32_t)point<(int16_t)mesh_half(g_eax+PC_STRAND_ROW_SEGMENTS));
}

static void strand_clock(void) {
    uint32_t timer=g_ebp+PC_STRAND_TIMER;
    mesh_store16(timer,fc_strand_countdown(mesh_half(timer),g_edi));
    if (fc_strand_reload_due(mesh_half(timer))) {
        g_edx|=FC_STRAND_REGENERATE;
        mesh_store16(timer,mesh_half(g_ebp+PC_STRAND_INTERVAL));
        mesh_store16(g_ebp+PC_STRAND_FLAGS,g_edx);
    }
}

static void strand_animate(uint32_t s) {
    g_edi=MEM32(s+44);
    g_ebx=fc_strand_decrement(mesh_half(g_ebp+PC_STRAND_RED_RATE),g_edi);
    g_eax=fc_strand_decrement(mesh_half(g_ebp+PC_STRAND_GREEN_RATE),g_edi);
    g_ecx=fc_strand_decrement(mesh_half(g_ebp+PC_STRAND_BLUE_RATE),g_edi);
    MEM32(s+32)=g_ebx;
    MEM32(s+28)=g_eax;
    MEM32(s+24)=g_ecx;
    if (g_edx&FC_STRAND_PERIODIC) strand_clock();
    MEM32(s+20)=g_esi=0;
    uint32_t count=mesh_half(g_ebp+PC_STRAND_ROW_COUNT);
    if ((int16_t)count>0) {
        player_flags(FK_NARROW(FK_CMP,16),count<<16,0,0);
        MEM32(s+40)=0;
        for (;;) {
            MEM32(s-4)=g_ecx;
            MEM32(s-8)=g_eax;
            MEM32(s-12)=g_ebx;
            MEM32(s-16)=g_esi;
            MEM32(s-20)=g_ebp;
            mesh_call(0x43d60f,FC_ENTRY(fc_guest_strandrow),s-24,5);
            MEM8(s+19)|=(uint8_t)g_eax;
            if (mesh_half(g_ebp+PC_STRAND_MOTION)) strand_interior(s);
            g_edx=mesh_i16(g_ebp+PC_STRAND_ROW_COUNT);
            g_ecx=MEM32(s+40)+PC_STRAND_ROW_BYTES;
            MEM32(s+20)=++g_esi;
            MEM32(s+40)=g_ecx;
            player_sub(g_esi,g_edx);
            if ((int32_t)g_esi>=(int32_t)g_edx) break;
            g_ecx=MEM32(s+24);
            g_eax=MEM32(s+28);
        }
    }
    uint8_t contributes=MEM8(s+19);
    g_eax=fc_frame_low8(g_eax,contributes);
    if (!contributes) g_eax=fc_frame_low16(g_eax,mesh_half(g_ebp+PC_STRAND_FLAGS));
    if (fc_strand_should_retire(g_eax,contributes))
        mesh_store16(g_ebp+PC_STRAND_FLAGS,g_eax|=FC_STRAND_MARKED);
    /* Clear the per-step request separately, including after a mark. */
    mesh_store16(g_ebp+PC_STRAND_FLAGS,mesh_half(g_ebp+PC_STRAND_FLAGS)&~FC_STRAND_REGENERATE);
}

void fc_guest_strandstep(void) {
    uint32_t s=g_esp-36;
    fc_frame_save(s+16);
    g_ebp=MEM32(s+40);
    MEM8(s+19)=0;
    g_ebx=fc_frame_low8(g_ebx,FC_STRAND_ATTACHED);
    strand_endpoint(s,1);
    strand_endpoint(s,0);
    g_edx=fc_frame_low16(g_edx,mesh_half(g_ebp+PC_STRAND_FLAGS));
    if (!(g_edx&FC_STRAND_HIDDEN)) strand_animate(s);
    fc_frame_return(s+16);
    player_add(s+16,20);
    g_esp=s+40;
}

enum {
    STRAND_CLIP=0x50e080,STRAND_OFFSET_Y=0x50e0c0,STRAND_POINTS=0x50e120,
    STRAND_OFFSET_X=0x50e280
};

static uint32_t strand_row(void) { return mesh_word(g_ebp+PC_STRAND_ROWS)+g_ebx; }

static int strand_attached(void) {
    uint32_t flags=mesh_byte(g_ebp+PC_STRAND_FLAGS);
    fc_frame_test8(flags,FC_STRAND_ATTACHED);
    return (flags&FC_STRAND_ATTACHED)!=0;
}

/* Reject only when both tips are beyond the view radius. A moving
 * attachment supplies its current position separately from its basis. */
static int strand_near_start(uint32_t s) {
    uint32_t row=strand_row();
    g_esi=MEM32(s+128);
    uint32_t start=mesh_word(row+PC_STRAND_ROW_POINTS);
    g_edi=mesh_word(g_esi+4);
    g_eax=mesh_word(start);
    g_eax-=mesh_word(g_esi);
    MEM32(s+60)=g_eax;
    g_ecx=mesh_word(mesh_word(row+PC_STRAND_ROW_POINTS)+4)-g_edi;
    g_edi=mesh_word(g_esi+8);
    MEM32(s+64)=g_ecx;
    g_edx=mesh_word(mesh_word(row+PC_STRAND_ROW_POINTS)+8)-g_edi;
    MEM32(s+68)=g_edx;
    if (strand_attached()) {
        g_edi=mesh_word(mesh_word(g_ebp+PC_STRAND_HEAD));
        MEM32(s+60)=g_eax+=mesh_word(g_edi+52);
        g_eax=mesh_word(g_ebp+PC_STRAND_HEAD);
        g_edi=mesh_word(g_eax);
        MEM32(s+64)=g_ecx+=mesh_word(g_edi+56);
        g_eax=mesh_word(g_eax);
        uint32_t z=mesh_word(g_eax+60);
        player_add(g_edx,z);
        MEM32(s+68)=g_edx+=z;
    }
    MEM32(s-4)=g_ecx=s+60;
    mesh_call(0x43e387,FC_ENTRY(fc_guest_length),s-8,1);
    return (int32_t)g_eax<0x20000;
}

static int strand_near_end(uint32_t s) {
    uint32_t row=strand_row();
    uint32_t offset=12*mesh_i16(row+PC_STRAND_ROW_SEGMENTS);
    g_ecx=mesh_word(mesh_word(row+PC_STRAND_ROW_POINTS)+offset);
    MEM32(s+60)=g_ecx-=mesh_word(g_esi);
    uint32_t start=mesh_word(row+PC_STRAND_ROW_POINTS);
    g_edx=mesh_word(start+12*mesh_i16(row+PC_STRAND_ROW_SEGMENTS)+4);
    MEM32(s+64)=g_edx-=mesh_word(g_esi+4);
    offset=12*mesh_i16(row+PC_STRAND_ROW_SEGMENTS);
    g_eax=mesh_word(mesh_word(row+PC_STRAND_ROW_POINTS)+offset+8);
    g_edi=mesh_word(g_esi+8);
    MEM32(s+68)=g_eax-=g_edi;
    if (strand_attached()) {
        g_esi=mesh_word(g_ebp+PC_STRAND_HEAD);
        g_edi=mesh_word(g_esi);
        MEM32(s+60)=g_ecx+=mesh_word(g_edi+52);
        g_ecx=mesh_word(g_esi);
        MEM32(s+64)=g_edx+=mesh_word(g_ecx+56);
        g_edx=mesh_word(g_esi);
        uint32_t z=mesh_word(g_edx+60);
        player_add(g_eax,z);
        MEM32(s+68)=g_eax+=z;
    }
    MEM32(s-4)=g_eax=s+60;
    mesh_call(0x43e40a,FC_ENTRY(fc_guest_length),s-8,1);
    return (int32_t)g_eax<0x20000;
}

/* Entry 0 starts the array, 1 restores the row cursor and 2 resumes
 * with the row address already available. */
static void strand_positions(uint32_t s,int local,int entry) {
    if (!entry) {
        g_ecx=mesh_word(g_ebp+PC_STRAND_ROWS);
        g_esi=0;
        g_edi=g_ebx+g_ecx;
        g_eax=mesh_i16(g_edi+PC_STRAND_ROW_SEGMENTS)+1;
        if ((int32_t)g_eax<=0) return;
        g_eax=0;
        g_ecx=STRAND_POINTS+2;
    } else if (entry==1) g_edi=MEM32(s+124);
    for (;;) {
        uint32_t first=mesh_word(g_edi+PC_STRAND_ROW_POINTS);
        for (unsigned i=0;i<3;i++) {
            uint32_t src=i?mesh_word(strand_row()+PC_STRAND_ROW_POINTS):first;
            uint32_t v=mesh_word(src+g_eax+4*i);
            if (!local) v-=mesh_word(g_edx+PC_VIEW_EYE+4*i);
            mesh_store16(g_ecx-2+2*i,fc_shift_signed(v,4));
        }
        g_eax+=12;
        g_ecx+=8;
        MEM32(s+124)=g_edi=strand_row();
        g_edi=mesh_i16(g_edi+PC_STRAND_ROW_SEGMENTS)+1;
        if ((int32_t)++g_esi>=(int32_t)g_edi) return;
        g_edi=MEM32(s+124);
    }
}

static void strand_basis(uint32_t s) {
    if (!strand_attached()) {
        mesh_copy(s+72,g_edx+PC_VIEW_MATRIX,12);
        g_esi=g_edx+88;
        g_edi=s+120;
        g_ecx=0;
        return;
    }
    g_eax=mesh_word(g_ebp+PC_STRAND_HEAD);
    g_esi=mesh_word(g_edx+PC_VIEW_EYE);
    MEM32(s-4)=3;
    g_edx+=PC_VIEW_MATRIX;
    MEM32(s+60)=mesh_word(mesh_word(g_eax)+40)-g_esi;
    uint32_t parent=mesh_word(g_eax);
    g_edi=mesh_word(g_edx+PC_VIEW_EYE_FROM_MATRIX+4);
    MEM32(s+64)=mesh_word(parent+44)-g_edi;
    parent=mesh_word(g_eax);
    g_esi=mesh_word(g_edx+PC_VIEW_EYE_FROM_MATRIX+8);
    MEM32(s+68)=mesh_word(parent+48)-g_esi;
    g_eax=mesh_word(g_eax);
    player_add(g_eax,4);
    MEM32(s-8)=g_ecx=s+72;
    MEM32(s-12)=g_eax+=4;
    MEM32(s-16)=g_edx;
    mesh_call(0x43e551,FC_ENTRY(fc_guest_transform_many),s-20,4);
    g_eax=mesh_word(PC_VIEW);
    MEM32(s-4)=1;
    MEM32(s-8)=g_ecx=s+108;
    MEM32(s-12)=g_edx=s+60;
    player_add(g_eax,PC_VIEW_MATRIX);
    MEM32(s-16)=g_eax+=PC_VIEW_MATRIX;
    mesh_call(0x43e56e,FC_ENTRY(fc_guest_transform_many),s-20,4);
}

static void strand_transform(uint32_t s) {
    int local=(mesh_byte(g_ebp+PC_STRAND_FLAGS)&FC_STRAND_ATTACHED)!=0;
    g_ecx=mesh_word(g_ebp+PC_STRAND_ROWS);
    g_edx=mesh_i16(g_ebx+g_ecx+PC_STRAND_ROW_SEGMENTS);
    player_flags(FK_INC,g_edx,1,0);
    MEM32(s-4)=++g_edx;
    MEM32(s-8)=MEM32(s-12)=STRAND_POINTS;
    MEM32(s-16)=g_eax=s+72;
    if (local) mesh_call(0x43e5a6,FC_ENTRY(fc_guest_model_local),s-20,0);
    else mesh_call(0x43e5be,FC_ENTRY(fc_guest_model_vector),s-20,0);
}

static void strand_project(uint32_t s) {
    g_ecx=mesh_word(g_ebp+PC_STRAND_ROWS);
    g_esp=s;
    g_edx=mesh_i16(g_ebx+g_ecx+PC_STRAND_ROW_SEGMENTS);
    player_flags(FK_INC,g_edx,1,s<16);
    MEM32(s-4)=++g_edx;
    MEM32(s-8)=STRAND_CLIP;
    MEM32(s-12)=STRAND_POINTS;
    mesh_call(0x43e5da,FC_ENTRY(fc_guest_projectpoints),s-16,3);
}

static int strand_begin_widths(uint32_t s) {
    uint32_t row=strand_row();
    uint32_t start=mesh_word(g_ebp+PC_STRAND_HEAD),end=mesh_word(g_ebp+PC_STRAND_TAIL);
    g_edi=mesh_i16(row+PC_STRAND_ROW_SEGMENTS)+1;
    int16_t from=(int16_t)mesh_half(start+28);
    int16_t to=(int16_t)mesh_half(end+28);
    g_esi=0;
    MEM32(s+24)=1;
    MEM32(s+48)=fc_strand_width_step(from,to,g_edi);
    MEM32(s+16)=(uint32_t)from<<4;
    g_ecx=0;
    if ((int32_t)g_edi<=0) return 0;
    g_edi=MEM32(s+24);
    MEM32(s+28)=0;
    MEM32(s+124)=0;
    MEM32(s+20)=g_eax=2;
    MEM32(s+36)=g_ecx=STRAND_CLIP-2;
    return 1;
}

static void strand_width(uint32_t s) {
    uint32_t clip=mesh_byte(g_ecx+g_eax);
    clip|=mesh_byte(STRAND_CLIP+g_edi);
    clip|=mesh_byte(STRAND_CLIP+g_esi);
    if (clip&1) return;
    uint32_t start=STRAND_POINTS+g_esi*8,end=STRAND_POINTS+g_edi*8;
    uint32_t width=fc_strand_projected_width(MEM32(s+16),(int16_t)mesh_half(start+4));
    MEM32(s+24)=width;
    uint32_t x=mesh_half(end+2);
    uint32_t i=MEM32(s+124);
    x-=mesh_half(start+2);
    uint32_t y=mesh_half(start);
    y-=mesh_half(end);
    mesh_store16(STRAND_OFFSET_X+i,x);
    mesh_store16(STRAND_OFFSET_Y+i,y);
    MEM32(s+40)=(uint32_t)(int16_t)x;
    MEM32(s+44)=(uint32_t)(int16_t)y;
    FcStrandOffset offset=fc_strand_offset((int16_t)x,(int16_t)y,width);
    if (offset.span) {
        mesh_store16(STRAND_OFFSET_X+i,offset.x);
        mesh_store16(STRAND_OFFSET_Y+i,offset.y);
    } else {
        mesh_store16(STRAND_OFFSET_Y+i,0);
        mesh_store16(STRAND_OFFSET_X+i,0);
    }
    g_eax=MEM32(s+20);
}

static int strand_next_width(uint32_t s) {
    uint32_t row=strand_row();
    g_esi=g_eax-2;
    g_edi=g_eax;
    g_ecx=mesh_i16(row+PC_STRAND_ROW_SEGMENTS);
    if ((int32_t)g_eax>(int32_t)g_ecx) g_edi=mesh_i16(row+PC_STRAND_ROW_SEGMENTS);
    uint32_t next=MEM32(s+16)+MEM32(s+48);
    MEM32(s+16)=(int32_t)next<0?0:next;
    MEM32(s+28)+=8;
    MEM32(s+124)+=2;
    MEM32(s+20)=++g_eax;
    g_edx=g_eax-2;
    ++g_ecx;
    return (int32_t)g_edx<(int32_t)g_ecx;
}

/* The thin stroke is extended by a pixel along the dominant axis.
 * Ties use the vertical axis. Preserve the upper halves of the clip
 * arguments and the carry from the last component comparison. */
static void strand_extend(void) {
    g_eax=mesh_word(0x511f90);
    if ((int32_t)g_eax>0) {
        player_test(g_eax);
        return;
    }
    g_edx=fc_frame_low16(g_edx,mesh_half(g_esi));
    g_eax=fc_frame_low16(g_eax,mesh_half(g_esi+8)-g_edx);
    g_edi=fc_frame_low16(g_edi,mesh_half(g_esi+2));
    g_ecx=fc_frame_low16(g_ecx,mesh_half(g_esi+10)-g_edi);
    int dx=(int16_t)g_eax,dy=(int16_t)g_ecx;
    uint32_t ax=(uint32_t)(dx<0?-dx:dx),ay=(uint32_t)(dy<0?-dy:dy);
    int both_negative=dx<0 && dy<0;
    if ((dx<0)!=(dy<0)) g_eax=ax;
    uint32_t carry=both_negative?ax>ay:ax<ay;
    if (ax>ay) {
        player_flags(dx<0?FK_DEC:FK_INC,g_edx,1,carry);
        g_edx+=dx<0?-1u:1u;
        mesh_store16(g_esi,g_edx);
    } else {
        player_flags(dy<0?FK_DEC:FK_INC,g_edi,1,carry);
        g_edi+=dy<0?-1u:1u;
        mesh_store16(g_esi+2,g_edi);
    }
}

static uint32_t strand_primitive(void) {
    uint32_t address=mesh_word(FC_DRAW_CURSOR);
    mesh_store(FC_DRAW_CURSOR,address+FC_DRAW_PACKET_BYTES);
    return address;
}

static uint32_t strand_channel(unsigned n) {
    return mesh_byte(strand_row()+PC_STRAND_ROW_RGB+n);
}

#ifdef FC_DESKTOP_PLAYER
static void strand_light(uint32_t s,uint32_t packet,unsigned vertices) {
    /* Direct shots join fixed endpoints. Boosted strikes join actors.
       Ignore attached and periodic generators, still sparks and the
       shield links that run from a fixed point to an actor. */
    unsigned flags=MEM16(g_ebp+PC_STRAND_FLAGS);
    if ((flags&(FC_STRAND_RETIRE_WHEN_EMPTY|FC_STRAND_PERIODIC|FC_STRAND_ATTACHED))!=
        FC_STRAND_RETIRE_WHEN_EMPTY || !MEM16(g_ebp+PC_STRAND_MOTION)) return;
    uint32_t head=MEM32(g_ebp+PC_STRAND_HEAD),tail=MEM32(g_ebp+PC_STRAND_TAIL);
    if (!head || !tail || !!MEM32(head)!=!!MEM32(tail) || !beam_visible(packet,vertices)) return;
    /* strand_extend reuses EDX. The saved index still identifies this
       segment in the unprojected row, including a clipped thin stroke. */
    uint32_t row=MEM32(g_ebp+PC_STRAND_ROWS)+g_ebx;
    uint32_t start=MEM32(row+PC_STRAND_ROW_POINTS)+12*MEM32(s+124);
    fc_light_emit(FC_LIGHT_ELECTRIC,beam_midpoint(start),0,MEM32(fc_draw_colour(packet,0)));
}
#endif

static void strand_line(uint32_t s) {
    MEM16(s+52)=mesh_half(g_esi+8);
    g_edx=fc_frame_low16(g_edx,mesh_half(g_esi+10));
    g_eax=fc_frame_low16(g_eax,mesh_half(g_esi+12));
    MEM16(s+54)=(uint16_t)g_edx;
    MEM32(s-4)=g_ecx=s+52;
    MEM32(s-8)=g_esi;
    MEM16(s+56)=(uint16_t)g_eax;
    mesh_call(0x43e8af,FC_ENTRY(fc_guest_clipviewline),s-12,2);
    if (!(g_eax&255)) return;
    uint32_t cmd=strand_primitive();
    mesh_store(cmd,(uint32_t)(int16_t)MEM16(s+20));
    mesh_store8(cmd+4,0x32);
    mesh_store8(cmd+6,2);
    mesh_store16(cmd+40,mesh_half(g_esi));
    mesh_store16(cmd+42,mesh_half(g_esi+2));
    mesh_store16(cmd+44,MEM16(s+52));
    mesh_store16(cmd+46,MEM16(s+54));
    mesh_store8(cmd+25,strand_channel(0));
    mesh_store8(cmd+26,strand_channel(1));
    uint32_t blue=strand_channel(2);
    mesh_store8(cmd+24,0);
    mesh_store8(cmd+27,blue);
#ifdef FC_DESKTOP_PLAYER
    strand_light(s,cmd,2);
#endif
}

/* A thick stroke consists of two shaded quads. Keep the two original
 * winding orders. The first corner is tested while vertices are still
 * being submitted. If none are visible, roll the cursor back. */
static int strand_visible(uint32_t cmd,int left,int16_t last_y) {
    if (left && (int16_t)mesh_half(cmd+42)<1920) return 1;
    for (uint32_t corner=44;corner<=48;corner+=4)
        if ((int16_t)mesh_half(cmd+corner)<(int16_t)g_edi &&
            (int16_t)mesh_half(cmd+corner+2)<1920) return 1;
    return (int16_t)mesh_half(cmd+52)<(int16_t)g_edi && last_y<1920;
}

static void strand_shade(uint32_t s,uint32_t cmd,int plus) {
    mesh_store8(cmd+4,0x5c);
    mesh_store8(cmd+6,2);
    mesh_store8(cmd+25,strand_channel(0));
    mesh_store8(cmd+26,strand_channel(1));
    uint32_t blue=strand_channel(2);
    if (!plus) mesh_store8(cmd+29,0);
    mesh_store8(cmd+27,blue);
    if (plus) {
        mesh_store8(cmd+29,strand_channel(0));
        mesh_store8(cmd+30,strand_channel(1));
        blue=strand_channel(2);
        mesh_store8(cmd+33,0);
        mesh_store8(cmd+31,blue);
        mesh_store8(cmd+34,0);
        mesh_store8(cmd+35,0);
        for (unsigned i=37;i<=39;i++) mesh_store8(cmd+i,0);
        mesh_store8(cmd+24,0);
    } else {
        mesh_store8(cmd+30,0);
        mesh_store8(cmd+31,0);
        for (unsigned i=33;i<=35;i++) mesh_store8(cmd+i,0);
        mesh_store8(cmd+37,strand_channel(0));
        mesh_store8(cmd+38,strand_channel(1));
        blue=strand_channel(2);
        mesh_store8(cmd+24,0);
        mesh_store8(cmd+39,blue);
    }
    mesh_store(cmd,(uint32_t)(int16_t)MEM16(s+20));
}

static uint32_t strand_corner(uint32_t address,uint32_t offset,int plus) {
    uint32_t v=mesh_half(address);
    uint32_t delta=mesh_half(offset);
    return plus?v+delta:v-delta;
}

static void strand_quad(uint32_t s,int plus) {
    uint32_t cmd=strand_primitive(),next=2*g_edx+2;
    uint32_t tail,start=MEM32(s+16);
    int left;
    mesh_store16(cmd+40,mesh_half(g_esi));
    mesh_store16(cmd+42,mesh_half(g_esi+2));
    if (plus) {
        mesh_store16(cmd+44,mesh_half(g_esi+8));
        mesh_store16(cmd+46,mesh_half(g_esi+10));
    } else {
        mesh_store16(cmd+44,strand_corner(g_esi,g_edi,0));
        mesh_store16(cmd+46,strand_corner(g_esi+2,start,0));
        g_edi=2560;
    }
    mesh_store16(cmd+48,strand_corner(g_esi+8,STRAND_OFFSET_X+next,plus));
    tail=strand_corner(g_esi+10,STRAND_OFFSET_Y+next,plus);
    if (plus) {
        mesh_store16(cmd+50,tail);
        mesh_store16(cmd+52,strand_corner(g_esi,MEM32(s+24),1));
        tail=strand_corner(g_esi+2,start,1);
        left=(int16_t)mesh_half(cmd+40)<(int16_t)g_edi;
    } else {
        left=(int16_t)mesh_half(cmd+40)<(int16_t)g_edi;
        mesh_store16(cmd+50,tail);
        mesh_store16(cmd+52,mesh_half(g_esi+8));
        tail=mesh_half(g_esi+10);
    }
    mesh_store16(cmd+54,tail);
    if (strand_visible(cmd,left,(int16_t)tail)) {
        strand_shade(s,cmd,plus);
#ifdef FC_DESKTOP_PLAYER
        strand_light(s,cmd,4);
#endif
    } else mesh_store(FC_DRAW_CURSOR,mesh_word(FC_DRAW_CURSOR)-FC_DRAW_PACKET_BYTES);
}

static void strand_render(unsigned resume) {
    uint32_t s=resume?g_esp+(resume==9?16:0):g_esp-120;
    switch (resume) {
        case 1: goto row;
        case 2: case 3: strand_positions(s,1,resume-1); goto basis;
        case 4: case 5: case 6: strand_positions(s,0,resume-4); goto basis;
        case 7: goto basis;
        case 8: goto transform;
        case 9: goto project;
        case 10: goto restore_width;
        case 11: goto width;
        case 12: g_eax=MEM32(s+20); goto advance_width;
        case 13: goto segment;
        case 14: mesh_store16(g_esi+2,g_edi); goto clip;
        case 15: goto clip;
        case 16: goto first_quad;
        case 17: goto second_quad;
        case 18: goto restore_segment;
        case 19: goto advance_segment;
        case 20: goto advance_row;
    }
    MEM32(s+12)=g_ebx;
    MEM32(s+8)=g_ebp;
    g_ebp=MEM32(s+124);
    if (mesh_byte(g_ebp+PC_STRAND_FLAGS+1)&(FC_STRAND_HIDDEN>>8)) goto done;
    g_ebx=0;
    int16_t rows=(int16_t)mesh_half(g_ebp+PC_STRAND_ROW_COUNT);
    MEM32(s+32)=0;
    if (rows<=0) goto done;
    MEM32(s+4)=g_edi;
    MEM32(s)=g_esi;
row:
    if (!strand_near_start(s) && !strand_near_end(s)) goto advance_row;
    g_eax=fc_frame_low8(g_eax,mesh_byte(g_ebp+PC_STRAND_FLAGS));
    g_edx=mesh_word(PC_VIEW);
    strand_positions(s,(g_eax&FC_STRAND_ATTACHED)!=0,0);
basis:
    strand_basis(s);
transform:
    strand_transform(s);
project:
    strand_project(s);
    if (!strand_begin_widths(s)) goto draw;
    goto width;
restore_width:
    g_ecx=MEM32(s+36);
width:
    strand_width(s);
advance_width:
    if (strand_next_width(s)) goto restore_width;
draw:
    g_eax=mesh_word(g_ebp+PC_STRAND_ROWS);
    MEM32(s+124)=g_edx=0;
    if ((int16_t)mesh_half(g_ebx+g_eax+PC_STRAND_ROW_SEGMENTS)<=0) goto advance_row;
    MEM32(s+16)=STRAND_OFFSET_Y;
    MEM32(s+24)=g_edi=STRAND_OFFSET_X;
    g_esi=STRAND_POINTS;
segment:
    g_ecx=fc_frame_low8(g_ecx,mesh_byte(STRAND_CLIP+g_edx));
    g_eax=fc_frame_low8(g_eax,mesh_byte(STRAND_CLIP+g_edx+1));
    g_ecx|=g_eax&255;
    if (g_ecx&1) goto advance_segment;
    g_eax=mesh_i16(g_esi+4);
    g_ecx=mesh_i16(g_esi+12);
    MEM32(s+20)=g_eax=fc_shift_signed(g_eax+g_ecx,1)-256;
    if (mesh_half(g_edi) || mesh_half(MEM32(s+16))) goto first_quad;
    strand_extend();
clip:
    strand_line(s);
    goto restore_segment;
first_quad:
    strand_quad(s,0);
second_quad:
    strand_quad(s,1);
restore_segment:
    g_edx=MEM32(s+124);
advance_segment:
    MEM32(s+16)+=2;
    ++g_edx;
    g_eax=mesh_word(g_ebp+PC_STRAND_ROWS);
    g_edi=MEM32(s+24)+2;
    g_esi+=8;
    g_ecx=mesh_i16(g_ebx+g_eax+PC_STRAND_ROW_SEGMENTS);
    MEM32(s+124)=g_edx;
    MEM32(s+24)=g_edi;
    if ((int32_t)g_edx<(int32_t)g_ecx) goto segment;
advance_row:
    g_ebx+=PC_STRAND_ROW_BYTES;
    g_edx=mesh_i16(g_ebp+PC_STRAND_ROW_COUNT);
    g_eax=++MEM32(s+32);
    if ((int32_t)g_eax<(int32_t)g_edx) goto row;
    g_esi=MEM32(s);
    g_edi=MEM32(s+4);
done:
    g_ebp=MEM32(s+8);
    g_ebx=MEM32(s+12);
    player_add(s+16,104);
    g_esp=s+124;
}

void fc_guest_stranddraw(void) { strand_render(0); }
void fc_guest_resume_stranddraw_0(void) { strand_render(1); }
void fc_guest_resume_stranddraw_1(void) { strand_render(2); }
void fc_guest_resume_stranddraw_2(void) { strand_render(3); }
void fc_guest_resume_stranddraw_3(void) { strand_render(4); }
void fc_guest_resume_stranddraw_4(void) { strand_render(5); }
void fc_guest_resume_stranddraw_5(void) { strand_render(6); }
void fc_guest_resume_stranddraw_6(void) { strand_render(7); }
void fc_guest_resume_stranddraw_7(void) { strand_render(8); }
void fc_guest_resume_stranddraw_8(void) { strand_render(9); }
void fc_guest_resume_stranddraw_9(void) { strand_render(10); }
void fc_guest_resume_stranddraw_10(void) { strand_render(11); }
void fc_guest_resume_stranddraw_11(void) { strand_render(12); }
void fc_guest_resume_stranddraw_12(void) { strand_render(13); }
void fc_guest_resume_stranddraw_13(void) { strand_render(14); }
void fc_guest_resume_stranddraw_14(void) { strand_render(15); }
void fc_guest_resume_stranddraw_15(void) { strand_render(16); }
void fc_guest_resume_stranddraw_16(void) { strand_render(17); }
void fc_guest_resume_stranddraw_17(void) { strand_render(18); }
void fc_guest_resume_stranddraw_18(void) { strand_render(19); }
void fc_guest_resume_stranddraw_19(void) { strand_render(20); }
