/* Guest boundary for moving pieces and procedural effect endpoints. */
#include "native_fragment.h"
#include "core/abi/rewrite_simulation_frame.h"

static inline void piece_word(uint32_t p,uint32_t value) { sim_write(p,value,4); }
static inline void piece_half(uint32_t p,uint32_t value) { sim_write(p,value,2); }
static inline uint32_t piece_add_half(uint32_t lhs,uint32_t rhs) {
    uint32_t a=lhs<<16,b=rhs<<16;
    player_flags(FK_NARROW(FK_ADD,16),a,b,a+b<a);
    return (a+b)>>16;
}

static void piece_spin(uint32_t sp) {
    g_eax=fc_frame_low16(g_eax,sim_read(g_esi+0x78,2));
    g_ecx=sim_i16(g_esi+0x76);
    g_edi=(uint32_t)(int16_t)g_eax-g_ecx;
    player_test(g_edi);
    if ((int32_t)g_edi>0) {
        sim_call(0x437b38,FC_ENTRY(fc_guest_rng_draw_primary),sp-16,0);
        g_edx=MEM32(sp+20);
        g_eax=piece_add_half(fc_piece_fraction(g_eax,g_edi),sim_read(g_esi+0x76,2));
        piece_half(g_edx,g_eax);
        sim_call(0x437b53,FC_ENTRY(fc_guest_rng_draw_primary),sp-16,0);
        g_eax=piece_add_half(fc_piece_fraction(g_eax,g_edi),sim_read(g_esi+0x76,2));
    } else {
        g_edx=MEM32(sp+20);
        piece_half(g_edx,g_eax);
        g_eax=fc_frame_low16(g_eax,sim_read(g_esi+0x78,2));
    }
    g_ecx=MEM32(sp+24);
    piece_half(g_ecx,g_eax);
}

/* The random radial term is added to the upper bound. Only the
 * directional term starts at the lower bound. Keep both draw sites. */
static void piece_launch(uint32_t sp) {
    g_eax=sim_i16(g_esi+0x68);
    g_ecx=sim_i16(g_esi+0x66);
    g_edi=g_eax-g_ecx;
    if ((int32_t)g_edi>0) {
        player_test(g_edi);
        sim_call(0x437bca,FC_ENTRY(fc_guest_rng_draw_primary),sp-16,0);
        g_eax=sim_i16(g_esi+0x66)+g_edi+fc_piece_fraction(g_eax,g_edi);
    }
    g_edi=MEM32(sp+32);
    g_ecx=fc_piece_rate(fc_shift_signed(sim_word(g_ebx),4),g_eax);
    piece_word(g_edi,g_ecx);
    g_edx=fc_piece_rate(fc_shift_signed(sim_word(g_ebx+4),4),g_eax);
    piece_word(g_edi+4,g_edx);
    g_ecx=fc_piece_rate(fc_shift_signed(sim_word(g_ebx+8),4),g_eax);
    piece_word(g_edi+8,g_ecx);
    if (g_edx>>31) piece_word(g_edi+4,0u-g_edx);
    g_eax=sim_i16(g_esi+0x6c);
    g_edx=sim_i16(g_esi+0x6a);
    g_ebx=g_eax-g_edx;
    if ((int32_t)g_ebx>0) {
        player_test(g_ebx);
        sim_call(0x437c2c,FC_ENTRY(fc_guest_rng_draw_primary),sp-16,0);
        g_ecx=sim_i16(g_esi+0x6a);
        g_eax=g_ecx+fc_piece_fraction(g_eax,g_ebx);
    }
    if (g_eax) {
        uint32_t dx=sim_i16(g_esi+0x70);
        uint32_t x=sim_word(g_edi);
        uint32_t y=sim_word(g_edi+4);
        piece_word(g_edi,x+fc_piece_rate(dx,g_eax));
        g_ecx=fc_piece_rate(sim_i16(g_esi+0x72),g_eax);
        piece_word(g_edi+4,y+g_ecx);
        g_edx=fc_piece_rate(sim_i16(g_esi+0x74),g_eax);
        piece_word(g_edi+8,g_eax=sim_word(g_edi+8)+g_edx);
    }
}

void fc_guest_piecespeed(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_esi=MEM32(sp+4);
    piece_spin(sp);
    sim_call(0x437b7b,FC_ENTRY(fc_guest_rng_draw_primary),sp-16,0);
    g_edi=MEM32(sp+28);
    uint32_t strength=1280+8*(g_eax&31);
    MEM32(sp-16)=g_ebx=MEM32(sp+8);
    piece_word(g_edi,strength);
    g_ecx=sim_i8(g_esi+0x7c)*strength;
    uint32_t acceleration=fc_piece_acceleration(g_ecx);
    g_eax=(int32_t)g_ecx>0;
    g_edx=acceleration<<4;
    player_shift(g_edx,(acceleration>>28)&1);
    piece_word(g_edi,g_edx);
    sim_call(0x437bb2,FC_ENTRY(fc_guest_normalize),sp-20,1);
    piece_launch(sp);

    g_eax=fc_frame_low8(g_eax,MEM32(sp+16));
    if (g_eax&255) {
        uint32_t inherited=MEM32(sp+12);
        uint32_t x=sim_word(g_edi);
        uint32_t y=sim_word(g_edi+4);
        uint32_t dx=sim_word(inherited);
        g_ecx=sim_word(g_edi+8);
        piece_word(g_edi,x+dx);
        g_edx=sim_word(inherited+4);
        piece_word(g_edi+4,y+g_edx);
        g_eax=sim_word(inherited+8);
        g_ecx+=g_eax;
        piece_word(g_edi+8,g_ecx);
    }
    uint32_t mode=sim_read(g_esi+0x7b,1);
    player_flags(FK_NARROW(FK_TEST,24),mode<<24,4u<<24,0);
    if (mode&4) piece_word(g_edi+4,0);
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

static void mark_unowned(uint32_t actor) {
    uint32_t status=sim_read(actor+15,1)|1;
    player_flags(FK_NARROW(FK_TEST,24),status<<24,status<<24,0);
    sim_write(actor+15,status,1);
}

static void model_orientation(uint32_t s) {
    uint32_t piece=sim_word(g_esi+0x80);
    MEM32(s-4)=g_ecx=s+32;
    MEM32(s-8)=0;
    MEM32(s-12)=g_edx=sim_i16(piece+6);
    MEM32(s-16)=g_eax=sim_i16(piece+4);
    sim_call(0x437d4f,FC_ENTRY(fc_guest_worldbasis),s-20,4);
    MEM32(s-4)=3;
    MEM32(s-8)=g_ecx=g_ebp+4;
    MEM32(s-12)=g_edx=g_esi+0x34;
    MEM32(s-16)=g_eax=s+32;
    sim_call(0x437d66,FC_ENTRY(fc_guest_transform_many),s-20,4);
}

static void model_integrate(uint32_t s) {
    uint32_t state=sim_word(g_esi+0x80);
    MEM32(s+20)=0;
    MEM32(s+24)=sim_word(state);
    MEM32(s+28)=0;
    g_edi=MEM32(s+76);
    g_ebx=g_edi*218;
    g_edx=g_edi*27;
    player_shift(g_ebx,(g_edi*109)>>31);
    MEM32(s-4)=g_eax=state+12;
    MEM32(s-8)=g_ebx;
    MEM32(s-12)=g_ecx=s+20;
    MEM32(s-16)=g_eax;
    sim_call(0x437d9c,FC_ENTRY(fc_guest_advance_coarse),s-20,4);
    g_ebp+=40;
    uint32_t p=sim_word(g_esi+0x80);
    player_add(p,12);
    MEM32(s-4)=g_ebp;
    MEM32(s-8)=g_ebx;
    MEM32(s-12)=g_edx=p+12;
    MEM32(s-16)=g_ebp;
    sim_call(0x437db4,FC_ENTRY(fc_guest_advance_coarse),s-20,4);
    g_eax=sim_word(g_esi+0x80);
    g_ecx=fc_piece_rate(sim_i16(g_eax+8),g_edi);
    piece_half(g_eax+4,sim_read(g_eax+4,2)+g_ecx);
    g_eax=sim_word(g_esi+0x80);
    g_edx=fc_piece_rate(sim_i16(g_eax+10),g_edi);
    piece_half(g_eax+6,piece_add_half(sim_read(g_eax+6,2),g_edx));
}

void fc_guest_modelpiece(void) {
    uint32_t s=g_esp-68;
    MEM32(s+12)=g_ebx;
    MEM32(s+8)=g_ebp;
    MEM32(s+4)=g_esi;
    MEM32(s)=g_edi;
    g_esi=MEM32(s+72);
    g_edi=0;
    g_eax=sim_word(g_esi+0x1c);
    g_ebp=0;
    if (g_eax && (sim_read(g_eax+0x39,1)&2))
        g_eax=g_ebp=sim_word(g_eax+0x34);
    MEM32(s+16)=g_ebp;
    if (!g_ebp) mark_unowned(g_esi);
    else {
        player_sub(g_ebp,0);
        model_orientation(s);
        model_integrate(s);
        MEM32(s-4)=0;
        MEM32(s-8)=0;
        MEM32(s-12)=0;
        MEM32(s-16)=g_ebp;
        sim_call(0x437deb,FC_ENTRY(fc_guest_floorquery),s-20,4);
        g_ecx=MEM32(s+16);
        uint32_t height=sim_word(g_ecx+0x2c);
        uint32_t state=sim_word(g_esi+0x80);
        if ((int32_t)height<=(int32_t)g_eax) {
            g_edx=state;
            piece_half(state+24,65535);
        } else {
            /* Attached pieces retain exact zero when time expires. */
            g_eax=fc_frame_low16(g_eax,sim_read(state+24,2));
            if ((int16_t)g_eax>0) piece_half(state+24,g_eax-=g_edi);
        }
    }
    g_edi=MEM32(s);
    g_esi=MEM32(s+4);
    g_ebp=MEM32(s+8);
    g_ebx=MEM32(s+12);
    player_add(s+16,52);
    g_esp=s+72;
}

static void loose_position(uint32_t s) {
    uint32_t accel=sim_word(g_esi+0x40);
    g_ecx=sim_word(g_esi+0x38);
    uint32_t mode=sim_read(g_esi+0x28,1);
    g_eax=fc_frame_low8(MEM32(s+28),mode);
    g_edi=g_esi+0x4c;
    g_edx=fc_piece_velocity(accel,g_ebx);
    g_ecx+=g_edx;
    piece_word(g_esi+0x38,g_ecx);
    if (mode&128) {
        uint32_t model=sim_word(g_edi);
        player_add(model,40);
        g_eax=model+40;
        MEM32(s-4)=g_eax;
        MEM32(s-12)=g_ecx=g_esi+0x34;
        MEM32(s-16)=g_eax;
    } else {
        player_flags(FK_NARROW(FK_TEST,24),mode<<24,128u<<24,0);
        MEM32(s-4)=g_edi;
        MEM32(s-12)=g_edx=g_esi+0x34;
        MEM32(s-16)=g_edi;
    }
    MEM32(s-8)=g_ebx;
    sim_call(0x437eb1,FC_ENTRY(fc_guest_advance_coarse),s-20,4);
}

static void loose_floor(uint32_t s) {
    uint32_t mode=sim_read(g_esi+0x28,1);
    g_eax=fc_frame_low8(g_eax,mode);
    MEM32(s-4)=0;
    MEM32(s-8)=0;
    MEM32(s-12)=0;
    if (mode&128) {
        uint32_t model=sim_word(g_edi);
        player_add(model,40);
        MEM32(s-16)=g_eax=model+40;
        sim_call(0x437ef7,FC_ENTRY(fc_guest_floorquery),s-20,4);
        g_ecx=sim_word(sim_word(g_edi)+0x2c);
    } else {
        player_flags(FK_NARROW(FK_TEST,24),mode<<24,128u<<24,0);
        MEM32(s-16)=g_edi;
        sim_call(0x437f07,FC_ENTRY(fc_guest_floorquery),s-20,4);
        g_ecx=sim_word(g_esi+0x50);
    }
    if ((int32_t)g_ecx<=(int32_t)g_eax) piece_half(g_esi+0x44,65535);
}

static void loose_update(uint32_t s) {
    loose_position(s);
    uint32_t yaw=sim_i16(g_esi+0x32);
    uint32_t pitch=sim_i16(g_esi+0x30);
    piece_half(g_esi+0x2e,sim_read(g_esi+0x2e,2)+fc_piece_rate(yaw,g_ebp));
    g_ecx=MEM32(s+24);
    g_eax=fc_piece_rate(pitch,g_ebp);
    piece_half(g_esi+0x2c,sim_read(g_esi+0x2c,2)+g_eax);
    /* Stagger floor work using list position, even on a new list. */
    g_edx=MEM32(s+16)^g_ecx;
    if (!(g_edx&7)) loose_floor(s);
    g_eax=fc_frame_low16(g_eax,sim_read(g_esi+0x44,2));
    if ((int16_t)g_eax>0) {
        g_eax-=g_ebp;
        piece_half(g_esi+0x44,g_eax);
        if ((int16_t)g_eax<=0) piece_half(g_esi+0x44,65535);
    }
    g_esi=sim_word(g_esi+0x48);
    ++MEM32(s+24);
    player_test(g_esi);
}

void fc_guest_loosepiece(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_ebp;
    g_ebp=MEM32(sp+8);
    g_ecx=MEM32(sp+4);
    MEM32(sp-16)=g_esi;
    g_esi=sim_word(g_ecx+0x84);
    g_eax=27*g_ebp;
    if (!g_esi) mark_unowned(g_ecx);
    else {
        g_ebx=218*g_ebp;
        MEM32(sp-20)=g_edi;
        MEM32(sp-4)=sim_word(0x511f40);
        MEM32(sp+4)=0;
        MEM32(sp+8)=fc_shift_signed(g_ebx,2);
        do loose_update(sp-20); while (g_esi);
        g_edi=MEM32(sp-20);
    }
    g_esi=MEM32(sp-16);
    g_ebp=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

static void ring_compare(uint32_t value,uint32_t maximum) {
    player_flags(FK_NARROW(FK_CMP,16),value<<16,maximum<<16,(uint16_t)value<maximum);
}

static void ring_vertices(uint32_t s,int shaped) {
    g_esi+=g_ebx*8+4;
    player_test(g_edi=0);
    do {
        uint32_t angle=(uint32_t)(int16_t)g_edi;
        if (shaped) {
            g_ecx=s+20;
            g_edx=s+16;
            g_eax=angle;
        } else {
            g_edx=s+20;
            g_eax=s+16;
            g_ecx=angle;
        }
        MEM32(s-4)=s+20;
        MEM32(s-8)=s+16;
        MEM32(s-12)=angle;
        sim_call(shaped?0x417ed8:0x417f52,FC_ENTRY(fc_guest_sincos),s-16,3);
        uint32_t sine=fc_shift_signed(MEM32(s+16),4);
        uint32_t cosine=fc_shift_signed(MEM32(s+20),4);
        MEM32(s+16)=sine;
        MEM32(s+20)=cosine;
        g_edx=MEM32(s+24);
        piece_half(g_esi-4,fc_shift_signed(sine*g_edx,12));
        uint32_t y=MEM32(s+28);
        if (shaped) {
            g_ebp=MEM32(s+56);
            y=fc_shift_signed(y*MEM32(s+40),12);
        }
        piece_half(g_esi-2,y);
        g_ecx=fc_shift_signed(cosine*g_edx,12);
        piece_half(g_esi,g_ecx);
        ++g_ebx;
        g_esi+=8;
        g_edi+=g_ebp;
        ring_compare(g_edi,512);
    } while ((int16_t)g_edi<=512);
}

/* Emit the pole once, then include both edges of each latitude.
 * The shaped variant ramps the vertical amplitude up each ring. */
void fc_guest_ringmesh(void) {
    uint32_t s=g_esp-48;
    MEM32(s+12)=g_ebx;
    MEM32(s+8)=g_ebp;
    MEM32(s+4)=g_esi;
    MEM32(s)=g_edi;
    g_ebp=MEM32(s+56);
    g_edi=0;
    int shaped=(uint16_t)MEM32(s+60)!=0;
    g_esi=MEM32(s+52);
    if (shaped) {
        int32_t step=(int16_t)g_ebp;
        int32_t rings=step?1024/step:0;
        MEM32(s+32)=g_ecx=2048;
        g_edx=rings?(uint32_t)(2048%rings):0;
        MEM32(s+44)=g_eax=rings?(uint32_t)(2048/rings):0;
    } else g_eax=g_esi;
    piece_half(g_esi,0);
    piece_half(g_esi+2,shaped?2048:4096);
    piece_half(g_esi+4,0);
    g_ebx=1;
    MEM32(s+36)=g_ebp;
    ring_compare(g_ebp,1024);
    while ((int16_t)MEM32(s+36)<=1024) {
        g_esi=MEM32(s+52);
        MEM32(s-4)=g_eax=s+28;
        MEM32(s-8)=g_ecx=s+24;
        MEM32(s-12)=g_edx=(uint32_t)(int16_t)MEM32(s+36);
        sim_call(0x417e91,FC_ENTRY(fc_guest_sincos),s-16,3);
        MEM32(s+24)=fc_shift_signed(MEM32(s+24),4);
        MEM32(s+28)=fc_shift_signed(MEM32(s+28),4);
        if (shaped) MEM32(s+40)=(uint32_t)(int16_t)MEM32(s+32);
        ring_vertices(s,shaped);
        if (shaped) {
            g_ecx=MEM32(s+44);
            MEM32(s+32)+=g_ecx;
        }
        MEM32(s+36)=g_eax=MEM32(s+36)+g_ebp;
        ring_compare(g_eax,1024);
    }
    g_edi=MEM32(s);
    g_esi=MEM32(s+4);
    g_ebp=MEM32(s+8);
    g_ebx=MEM32(s+12);
    player_add(s+16,32);
    g_esp=s+52;
}

static uint32_t line_mode(uint32_t p,uint32_t mask) {
    uint32_t value=sim_read(p,1);
    player_flags(FK_NARROW(FK_TEST,24),value<<24,mask<<24,0);
    return value&mask;
}

/* Static points use an absolute radius. Attached points can specify a
 * negative scale relative to the model. The link can also keep them
 * in model space until a later terrain lookup. */
static void line_resolve(uint32_t s) {
    if (!g_eax) {
        g_ecx=sim_read(g_ebx+26,2);
        g_edi=g_ebx+12;
        g_eax=(int16_t)g_ecx<0?65535:0;
        g_ebp=(g_eax+g_ecx)^g_eax;
        return;
    }
    g_ecx=line_mode(g_ebx+24,16);
    g_edx=fc_frame_low8(g_edx,sim_read(g_ebx+12,1));
    MEM32(s-4)=g_esi;
    MEM32(s-8)=g_ecx;
    MEM32(s-12)=g_edx;
    MEM32(s-16)=g_eax;
    sim_call(0x43df01,FC_ENTRY(fc_guest_socketselect),s-20,4);
    g_eax=fc_frame_low8(g_eax,MEM32(s+68));
    g_edi=g_esi;
    if (!(g_eax&255)) {
        uint32_t model=sim_word(g_ebx);
        player_add(model,4);
        MEM32(s-4)=1;
        MEM32(s-8)=g_esi;
        MEM32(s-12)=g_esi;
        MEM32(s-16)=g_eax=model+4;
        sim_call(0x43df1d,FC_ENTRY(fc_guest_transform_many),s-20,4);
        uint32_t current=sim_word(g_ebx);
        uint32_t x=sim_word(g_esi);
        x+=sim_word(current+40);
        g_edx=sim_word(g_esi+4);
        piece_word(g_esi,x);
        g_edx+=sim_word(sim_word(g_ebx)+44);
        g_ecx=sim_word(g_esi+8);
        piece_word(g_esi+4,g_edx);
        g_edx=sim_word(g_ebx);
        g_eax=sim_word(g_edx+48);
        g_ecx+=g_eax;
        piece_word(g_esi+8,g_ecx);
    }
    g_eax=fc_frame_low16(g_eax,sim_read(g_ebx+26,2));
    MEM32(s+68)=fc_frame_low8(MEM32(s+68),0);
    if ((int16_t)g_eax<0) {
        g_ecx=sim_word(g_ebx);
        g_edx=(uint32_t)(int16_t)g_eax;
        g_ebp=fc_shift_signed(0u-sim_i16(g_ecx+0x46)*g_edx,12);
    } else g_ebp=g_eax;
}

static void line_player(uint32_t s) {
    /* The choice and admission draws are separate. A failed
     * admission still advances the primary stream twice. */
    sim_call(0x43df77,FC_ENTRY(fc_guest_rng_draw_primary),s-4,0);
    uint32_t players=sim_word(0x511f50);
    MEM32(s+16)=g_edx=players?g_eax%players:0;
    g_eax=players?g_eax/players:0;
    player_test(0);
    sim_call(0x43df88,FC_ENTRY(fc_guest_rng_draw_primary),s-4,0);
    if (!(g_eax&1)) return;
    uint32_t x=sim_word(g_edi);
    MEM32(s+24)=sim_read(MEM32(s+64)+14,1)&32?4:5;
    MEM32(s+72)=g_eax=sim_word(0x511fd0+4*MEM32(s+16));
    MEM32(s-4)=g_ecx=s+48;
    MEM32(s+48)=x-sim_word(g_eax+0x5c);
    uint32_t y=sim_word(g_edi+4);
    MEM32(s+52)=y-sim_word(g_eax+0x60);
    uint32_t z=sim_word(g_edi+8);
    uint32_t pz=sim_word(g_eax+0x64);
    player_sub(z,pz);
    MEM32(s+56)=g_edx=z-pz;
    sim_call(0x43dfde,FC_ENTRY(fc_guest_distance3),s-8,1);
    g_eax=fc_shift_signed(g_eax,MEM32(s+24));
    g_edx=(uint32_t)(int16_t)g_ebp;
    g_ecx=sim_i16(MEM32(s+72)+0x6e)+g_edx;
    if ((int32_t)g_eax<(int32_t)g_ecx) {
        MEM32(s+20)=MEM32(s+16);
        g_edi=MEM32(s+72)+0x5c;
        g_ebp=0;
    }
}

/* The caller supplies the two result slots before drawing an angle. */
static void line_wave(uint32_t s,uint32_t site,uint32_t sine,uint32_t cosine) {
    MEM32(s-4)=cosine;
    MEM32(s-8)=sine;
    sim_call(site,FC_ENTRY(fc_guest_rng_draw_secondary),s-12,0);
    player_flags(FK_TEST,g_eax,4095,0);
    g_eax&=4095;
    MEM32(s-12)=g_eax;
    sim_call(site+11,FC_ENTRY(fc_guest_sincos),s-16,3);
}

static void line_sphere(uint32_t s) {
    g_eax=s+24;
    g_ecx=s+28;
    line_wave(s,0x43e1d2,g_ecx,g_eax);
    g_edx=s+32;
    g_eax=s+16;
    line_wave(s,0x43e1ef,g_eax,g_edx);
    g_ecx=fc_shift_signed(MEM32(s+24),2);
    uint32_t radius=(uint32_t)(int16_t)g_ebp;
    uint32_t dx=fc_shift_signed(fc_shift_signed(MEM32(s+16),2)*g_ecx,16);
    g_ebx=sim_word(g_edi);
    piece_word(g_esi,g_ebx+fc_piece_rate(dx,radius));
    uint32_t dy=fc_shift_signed(0u-MEM32(s+28),4);
    g_ebx=sim_word(g_edi+4);
    piece_word(g_esi+4,g_ebx+fc_piece_rate(dy,radius));
    uint32_t dz=fc_shift_signed(fc_shift_signed(MEM32(s+32),2)*g_ecx,16);
    uint32_t offset=fc_piece_rate(dz,radius);
    g_eax=sim_word(g_edi+8);
    player_add(offset,g_eax);
    piece_word(g_esi+8,g_edx=offset+g_eax);
}

static void line_floor(uint32_t s,uint32_t site,uint32_t query,int local) {
    sim_call(site,FC_ENTRY(fc_guest_rng_draw_secondary),s-4,0);
    player_test(g_eax|=0xfffffffeu);
    MEM32(s-4)=g_eax;
    MEM32(s-8)=query;
    if (local) g_eax=query;
    sim_call(local?0x43e15a:site+10,FC_ENTRY(fc_guest_floorshift),s-12,2);
}

static void line_previous(uint32_t s) {
    g_edx=sim_word(g_ebp);
    piece_word(g_esi,g_edx);
    g_eax=sim_word(g_ebp+8);
    piece_word(g_esi+8,g_eax);
    line_floor(s,0x43e075,g_ebp,0);
    piece_word(g_esi+4,g_eax);
    g_ecx=sim_word(g_ebx);
    player_test(g_ecx);
    if (!g_ecx) return;
    g_ecx=MEM32(s+64);
    if (!line_mode(g_ecx+14,8)) return;
    uint32_t first=sim_word(g_ecx+4);
    g_ebx=sim_word(g_esi);
    MEM32(s+68)=fc_frame_low8(MEM32(s+68),0);
    g_ebx-=sim_word(sim_word(first)+40);
    piece_word(g_esi,g_ebx);
    g_eax-=sim_word(sim_word(sim_word(g_ecx+4))+44);
    piece_word(g_esi+4,g_eax);
    g_ecx=sim_word(sim_word(g_ecx+4));
    uint32_t z=sim_word(g_esi+8);
    g_edx=sim_word(g_ecx+48);
    player_sub(z,g_edx);
    piece_word(g_esi+8,g_eax=z-g_edx);
}

static void line_local_floor(uint32_t s) {
    /* The query runs in the world frame. Translate the result back
     * through the first endpoint's model, reading it again per axis. */
    uint32_t first=sim_word(g_ebx+4);
    g_eax+=sim_word(sim_word(first)+40);
    MEM32(s+36)=g_eax;
    g_ebp=sim_word(sim_word(first)+44);
    MEM32(s+40)=g_ebp;
    g_ecx+=sim_word(sim_word(first)+48);
    g_eax+=sim_word(g_edi);
    g_edx=sim_word(g_edi+4);
    MEM32(s+36)=g_eax;
    g_eax=sim_word(g_edi+8);
    g_ebp+=g_edx;
    player_add(g_ecx,g_eax);
    g_ecx+=g_eax;
    MEM32(s+40)=g_ebp;
    MEM32(s+44)=g_ecx;
    line_floor(s,0x43e14c,s+36,1);
    first=sim_word(g_ebx+4);
    MEM32(s+40)=g_eax;
    MEM32(s+68)=fc_frame_low8(MEM32(s+68),0);
    uint32_t x=MEM32(s+36)-sim_word(sim_word(first)+40);
    piece_word(g_esi,x);
    g_edi=sim_word(sim_word(sim_word(g_ebx+4))+44);
    piece_word(g_esi+4,g_eax-g_edi);
    g_edx=sim_word(g_ebx+4);
    g_eax=sim_word(g_edx);
    uint32_t z=sim_word(g_eax+48);
    player_sub(MEM32(s+44),z);
    piece_word(g_esi+8,g_ecx=MEM32(s+44)-z);
}

static void line_terrain(uint32_t s) {
    /* Draw both values before deciding whether to reuse the
     * previous endpoint. Changing this order shifts later effects. */
    sim_call(0x43e021,FC_ENTRY(fc_guest_rng_draw_secondary),s-4,0);
    g_edx=(uint32_t)(int16_t)g_ebp;
    uint32_t product=(g_eax&4095)*g_edx;
    player_shift(product>>12,(product>>11)&1);
    MEM32(s+72)=product>>12;
    g_ecx=s+36;
    g_eax=s+44;
    line_wave(s,0x43e042,g_ecx,g_eax);
    uint32_t flags=sim_read(g_ebx+24,1);
    g_eax=fc_frame_low8(g_eax,flags);
    g_ecx=0;
    MEM32(s+40)=0;
    if (flags&8) {
        g_ebp=MEM32(s+76);
        player_sub(g_ebp,0);
        if (g_ebp) { line_previous(s);return; }
    }
    uint32_t radius=(uint32_t)(int16_t)MEM32(s+72);
    MEM32(s+36)=g_eax=fc_piece_rate(fc_shift_signed(MEM32(s+36),4),radius);
    MEM32(s+44)=g_ecx=fc_piece_rate(fc_shift_signed(MEM32(s+44),4),radius);
    if (sim_word(g_ebx)) {
        g_ebx=MEM32(s+64);
        if (line_mode(g_ebx+14,8)) { line_local_floor(s);return; }
    }
    piece_word(g_esi,sim_word(g_edi)+g_eax);
    piece_word(g_esi+4,g_eax=sim_word(g_edi+4));
    uint32_t z=sim_word(g_edi+8);
    player_add(z,g_ecx);
    piece_word(g_esi+8,g_edx=z+g_ecx);
    line_floor(s,0x43e1ae,g_esi,0);
    piece_word(g_esi+4,g_eax);
}

void fc_guest_resume_lineends_0(void) {
    uint32_t s=g_esp;
    g_eax=fc_frame_low8(g_eax,MEM32(s+68));
    if (g_eax&255) {
        uint32_t link=MEM32(s+64);
        uint32_t x=sim_word(g_esi);
        piece_word(g_esi,x-sim_word(sim_word(sim_word(link+4))+40));
        uint32_t y=sim_word(sim_word(sim_word(link+4))+44);
        g_edx=sim_word(g_esi+4)-y;
        piece_word(g_esi+4,g_edx);
        g_ecx=sim_word(sim_word(sim_word(link+4))+48);
        piece_word(g_esi+8,g_eax=sim_word(g_esi+8)-g_ecx);
    }
    g_eax=fc_frame_low16(g_eax,MEM32(s+20));
    g_edi=MEM32(s);
    g_esi=MEM32(s+4);
    g_ebp=MEM32(s+8);
    g_ebx=MEM32(s+12);
    player_add(s+16,44);
    g_esp=s+64;
}

void fc_guest_lineends(void) {
    uint32_t s=g_esp-60;
    MEM32(s+12)=g_ebx;
    g_ebx=MEM32(s+68);
    g_ecx=0;
    MEM32(s+8)=g_ebp;
    g_eax=sim_word(g_ebx);
    MEM32(s+4)=g_esi;
    MEM32(s)=g_edi;
    MEM32(s+20)=UINT32_MAX;
    uint32_t local=0;
    if (g_eax) {
        g_edx=MEM32(s+64);
        local=(sim_read(g_edx+14,1)&8)!=0;
    }
    MEM32(s+68)=fc_frame_low8(g_ebx,local);
    g_esi=MEM32(s+72);
    if (!g_ebx) {
        player_sub(0,0);
        for (unsigned i=0;i<12;i+=4) piece_word(g_esi+i,0);
    } else {
        line_resolve(s);
        if (line_mode(g_ebx+24,2)) line_player(s);
        if (!(int16_t)g_ebp) {
            player_flags(FK_NARROW(FK_TEST,16),0,0,0);
            g_ecx=sim_word(g_edi);
            g_eax=g_esi;
            piece_word(g_eax,g_ecx);
            g_edx=sim_word(g_edi+4);
            piece_word(g_eax+4,g_edx);
            g_ecx=sim_word(g_edi+8);
            piece_word(g_eax+8,g_ecx);
        } else if (line_mode(g_ebx+24,9)) line_terrain(s);
        else line_sphere(s);
    }
    g_esp=s;
    fc_guest_resume_lineends_0();
}
