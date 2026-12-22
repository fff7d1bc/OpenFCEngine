/* Tactical display. The camera, 54-cell map, and screen-space pings
   use different scales and signed clipping rules. */
#include "native_tactical.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "rendering/view/rewrite_terrain_packet.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/rewrite_behavior_frame.h"

enum { RADAR_COLORS=0x50e380, RADAR_FRAME_SHEET=FC_DRAW_SHEETS+4*10 };

void fc_guest_radarbounds(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    uint32_t pad=MEM32(sp+8)-0x4000;
    uint32_t z=behavior_word(g_ecx+8);
    uint32_t x=behavior_word(g_ecx);
    MEM32(sp-12)=g_edi;
    uint32_t bound=behavior_word(0x4a3ae8)+pad;
    int outside=(int32_t)z<(int32_t)bound;
    if (!outside) {
        bound=behavior_word(0x4a3aec)-pad;
        outside=(int32_t)z>(int32_t)bound;
    }
    g_eax=outside;
    if (outside) behavior_store(g_ecx+8,bound);
    g_edx=behavior_word(0x4a3af0)+0x14000;
    outside=(int32_t)x<(int32_t)g_edx;
    if (!outside) {
        g_edx=behavior_word(0x4a3af4)-0x14000;
        outside=(int32_t)x>(int32_t)g_edx;
    }
    if (outside) {
        behavior_store(g_ecx,g_edx);
        g_eax|=2;
        player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
    } else player_sub(x,g_edx);
    g_esp=sp+4;
}

void fc_guest_radarmap(void) {
    uint32_t sp=g_esp;
    g_eax=behavior_word(PC_TERRAIN_GRID);
    if (!g_eax) {
        g_ecx=MEM32(sp+8);
        g_edx=MEM32(sp+4);
        behavior_store(g_ecx,0);
        behavior_store(g_edx,0);
        player_test(0);
    } else {
        uint32_t z=behavior_word(0x4a3ae8);
        uint32_t x=behavior_word(0x4a3af0);
        uint32_t a=fc_radar_value(MEM32(sp+12),z,behavior_word(0x4a3af8));
        uint32_t b=fc_radar_value(MEM32(sp+16),x,behavior_word(0x4a3afc));
        g_edx=MEM32(sp+4);
        behavior_store(g_edx,fc_radar_cell(a));
        g_ecx=fc_radar_cell(b);
        g_eax=MEM32(sp+8);
        if ((int32_t)b<0) player_test(0);
        else player_sub(b,53);
        behavior_store(g_eax,g_ecx);
    }
    g_esp=sp+4;
}

static void radar_ping(uint32_t f) {
    /* A rejected marker returns the last cull delta. Check X before
       reading the second coordinate or overwriting its projected slot. */
    uint32_t view=MEM32(f+36);
    g_eax=behavior_i16(g_ebp-2)<<9;
    g_eax-=behavior_word(view);
    g_edx=g_eax+g_ebx;
    if (!fc_radar_intersects(g_eax,g_ebx,MEM32(f+40))) return;
    g_edx=behavior_word(view+4);
    MEM16(f+20)=fc_radar_project(g_eax);
    g_eax=(behavior_i16(g_ebp)<<9)-g_edx;
    if (!fc_radar_intersects(g_eax,g_ebx,MEM32(f+44))) return;
    g_edx=MEM32(f+32);
    MEM16(f+22)=g_eax=fc_radar_project(g_eax);
    g_eax=behavior_al(g_eax,behavior_byte(g_edi+g_edx+168));
    player_flags(FK_TEST,g_eax,31,0);
    g_eax&=31;
    g_ecx=behavior_word(RADAR_COLORS+g_eax*4);
    g_edx=f+20;
    BEHAVIOR_INVOKE(f,0x452852,FC_ENTRY(fc_guest_glowfan),g_edx,g_ecx,0,32,g_esi,0xe00,0);
}

void fc_guest_radarheading(void) {
    uint32_t f=g_esp-28;
    MEM32(f+12)=g_ebp;
    g_ebp=MEM32(f+32);
    if (g_ebp) {
        MEM32(f+16)=g_ecx=behavior_word(g_ebp+164);
        if (g_ecx&0x492492) {
            MEM32(f+8)=g_edi;
            MEM32(f+4)=g_esi;
            g_esi=(behavior_word(0x511ee4)&255)*2;
            MEM32(f)=g_ebx;
            MEM16(f+24)=4096;
            g_ebx=103*g_esi;
            MEM32(f+40)=g_edx=MEM32(f+40)+g_ebx;
            MEM32(f+44)=g_eax=MEM32(f+44)+g_ebx;
            g_ebp+=178;
            for (g_edi=0;g_edi<8;++g_edi) {
                if (g_ecx&2) radar_ping(f);
                g_ebp+=4;
                MEM32(f+16)=g_ecx=MEM32(f+16)>>3;
            }
            g_ebx=MEM32(f);
            g_esi=MEM32(f+4);
            g_edi=MEM32(f+8);
        }
    }
    g_ebp=MEM32(f+12);
    player_add(f+16,12);
    g_esp=f+32;
}

/* The PA square precedes the tactical view test, so it can be the
   only primitive emitted for an offscreen unit. */
static void radar_square(uint32_t f) {
    if ((g_edi&0xe0)!=0x40 || behavior_byte(g_esi+PC_ACTOR_CLASS)!=FC_CLASS_SQUAD) return;
    if (behavior_word(behavior_word(PC_SESSION)+PC_SESSION_MODE)!=FC_SESSION_ASSAULT) return;
    unsigned split=MEM32(f+120)?behavior_byte(PC_SPLIT):0;
    g_ebx=split?100:0;
    player_flags(FK_NARROW(FK_TEST,24),split<<24,split<<24,0);
    if (!split) player_test(0);
    uint32_t x=behavior_word(g_esi+80);
    g_ecx=behavior_word(g_esi+88);
    g_edx=f+16;
    g_eax=f+120;
    BEHAVIOR_INVOKE(f,0x451750,FC_ENTRY(fc_guest_radarmap),g_eax,g_edx,g_ecx,x);
    uint32_t packet=behavior_word(FC_DRAW_CURSOR);
    g_edi&=31;
    uint32_t color=behavior_word(RADAR_COLORS+4*g_edi);
    behavior_store(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    MEM32(f+120)+=g_ebx;
    behavior_store(packet,0);
    behavior_store8(packet+4,0x35);
    behavior_store(packet+24,color);
    behavior_store16(packet+40,2*MEM32(f+120)+6);
    behavior_store(packet+44,0x40004);
    behavior_store16(packet+42,2*MEM32(f+16)+6);
}

static int radar_visible(uint32_t f) {
    unsigned type=behavior_byte(g_esi+22);
    g_eax=behavior_word(g_ebp+64);
    MEM8(f+120)=type;
    if (type==1) {
        g_ebp=behavior_word(g_esi+172)+604;
        g_eax=3*behavior_word(g_ebp+64);
    }
    g_ecx=behavior_word(g_esi+88);
    g_edx=MEM32(f+112);
    g_ebx=behavior_word(g_edx);
    if ((int32_t)(g_eax+g_ecx)<(int32_t)g_ebx) return 0;
    g_edi=MEM32(f+116);
    g_ecx-=g_eax;
    if ((int32_t)g_ecx>(int32_t)behavior_word(g_edi)) return 0;
    g_esi=behavior_word(g_esi+80);
    g_ebx=behavior_word(g_edx+4);
    g_ecx=g_eax+g_esi;
    if ((int32_t)g_ecx<(int32_t)g_ebx) return 0;
    g_esi-=g_eax;
    g_eax=behavior_word(g_edi+4);
    return (int32_t)g_esi<=(int32_t)g_eax;
}

static void radar_corners(uint32_t f) {
    uint32_t index=behavior_i16(g_ebp+72);
    uint32_t table=behavior_word(behavior_word(g_ebp)+52)+16*index+8;
    uint32_t x=behavior_i16(table);
    uint32_t dx=behavior_i16(table+6);
    g_edi=behavior_i16(table+10);
    g_ecx=behavior_i16(table+2);
    uint32_t z=behavior_i16(table+4);
    MEM32(f+116)=z;
    if (MEM8(f+120)==1) {
        dx*=3;
        g_edi*=3;
    }
    g_esi=x+dx;
    g_ebx=MEM32(f+108);
    MEM16(f+28)=MEM16(f+36)=z+g_edi;
    MEM16(f+24)=MEM16(f+48)=x-dx;
    if (behavior_byte(g_ebx+22)==1) g_ebp=g_ebx+40;
    MEM16(f+26)=MEM16(f+34)=MEM16(f+42)=MEM16(f+50)=g_ecx;
    MEM16(f+32)=MEM16(f+40)=g_esi;
    MEM16(f+44)=MEM16(f+52)=z-g_edi;
    g_edx=f+56;
    g_eax=f+24;
    player_add(g_ebp,4);
    g_ebp+=4;
    BEHAVIOR_INVOKE(f,0x4518b0,FC_ENTRY(fc_guest_model_world),g_ebp,g_eax,g_edx,4);
}

static void radar_arrow(uint32_t f) {
    uint32_t origin=MEM32(f+112);
    g_edi=behavior_word(origin);
    g_ebp=behavior_word(origin+4);
    uint32_t sum=0;
    for (unsigned i=0;i<4;++i) {
        uint32_t p=f+56+12*i;
        behavior_store(p+8,fc_radar_project(behavior_word(p+8)-g_edi));
        behavior_store(p,fc_radar_project(behavior_word(p)-g_ebp));
        sum+=behavior_word(p+4);
    }
    g_ecx=behavior_word(FC_DRAW_CURSOR);
    behavior_store(FC_DRAW_CURSOR,g_ecx+FC_DRAW_PACKET_BYTES);
    g_esi=behavior_word(RADAR_COLORS+4*(MEM32(f+20)&31));
    uint32_t depth=fc_radar_depth(sum);
    behavior_store(g_ecx,depth);
    behavior_store8(g_ecx+4,0x53);
    uint32_t z=fc_radar_middle(MEM32(f+64),MEM32(f+76));
    uint32_t x=fc_radar_middle(MEM32(f+56),MEM32(f+68));
    behavior_store16(g_ecx+40,z);
    behavior_store16(g_ecx+42,x);
    behavior_store16(g_ecx+44,MEM16(f+88));
    behavior_store16(g_ecx+46,MEM16(f+80));
    behavior_store16(g_ecx+48,MEM16(f+100));
    g_eax=behavior_lo(x,MEM16(f+92));
    behavior_store16(g_ecx+50,g_eax);
    g_edx=(g_esi>>1)&0x7f7f7f7f;
    behavior_store(g_ecx+32,g_esi);
    behavior_store(g_ecx+24,g_edx);
    behavior_store(g_ecx+28,g_esi);
    if (behavior_byte(g_ebx+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER) return;
    unsigned style=behavior_word(behavior_word(PC_SESSION)+PC_SESSION_MODE)==FC_SESSION_ASSAULT?8:0;
    g_ebp=MEM32(f+80);
    g_ebx=MEM32(f+88);
    g_edi=MEM32(f+100);
    uint32_t y=fc_radar_label(x+g_ebp+MEM32(f+92),&g_edx);
    g_ecx=fc_radar_label(z+g_ebx+g_edi,&g_edx);
    g_eax=g_edx>>31;
    player_shift(g_eax,(g_edx>>30)&1);
    BEHAVIOR_INVOKE(f,0x451a0a,FC_ENTRY(fc_guest_textdraw),0x48c838,g_ecx,y,style);
}

void fc_guest_radarunits(void) {
    uint32_t f=g_esp-104;
    behavior_save(g_esp-88);
    g_esi=MEM32(f+108);
    g_ebp=g_esi+40;
    MEM32(f+20)=g_edi=behavior_byte(g_esi+35);
    radar_square(f);
    if (radar_visible(f)) {
        radar_corners(f);
        radar_arrow(f);
    }
    behavior_return(f+16);
    player_add(f+16,88);
    g_esp=f+108;
}

static void radar_textured_frame(void) {
    g_esi=behavior_word(FC_DRAW_CURSOR);
    behavior_store(FC_DRAW_CURSOR,g_esi+FC_DRAW_PACKET_BYTES);
    uint32_t left=g_ebp*8+16,right=left+448;
    behavior_store16(g_esi+44,right);
    behavior_store16(g_esi+48,right);
    behavior_store(g_esi,0);
    behavior_store8(g_esi+4,0x8c);
    behavior_store8(g_esi+6,1);
    behavior_store16(g_esi+40,left);
    behavior_store16(g_esi+42,16);
    behavior_store16(g_esi+46,16);
    behavior_store16(g_esi+50,464);
    behavior_store16(g_esi+52,left);
    behavior_store16(g_esi+54,464);
    behavior_store(g_esi+16,behavior_word(behavior_word(RADAR_FRAME_SHEET)+48)+FC_DRAW_PALETTE_ROW_32);
    g_edx=(behavior_word(behavior_word(RADAR_FRAME_SHEET)+36)>>16)&0xff0f;
    behavior_store8(g_esi+5,g_edx);
    behavior_store(g_esi+20,behavior_word(behavior_word(RADAR_FRAME_SHEET)+40));
    behavior_store8(g_esi+10,254);
    behavior_store8(g_esi+12,254);
    behavior_store8(g_esi+7,10);
    behavior_store8(g_esi+8,142);
    behavior_store8(g_esi+9,1);
    behavior_store8(g_esi+11,1);
    behavior_store8(g_esi+13,113);
    behavior_store8(g_esi+14,142);
    behavior_store8(g_esi+15,113);
    g_edi=behavior_word(FC_DRAW_CURSOR);
    g_eax=g_edi+FC_DRAW_PACKET_BYTES;
    player_add(g_edi,FC_DRAW_PACKET_BYTES);
    behavior_store(FC_DRAW_CURSOR,g_eax);
    behavior_copy(g_edi,g_esi,FC_DRAW_PACKET_BYTES/4);
    g_ecx=0;
    g_edi+=FC_DRAW_PACKET_BYTES;
    g_esi+=FC_DRAW_PACKET_BYTES;
}

static void radar_flat_frame(uint32_t f) {
    MEM32(f+24)=g_edi=40;
    MEM32(f+28)=0;
    g_ecx=0x48c5e4;
    for (g_esi=0;g_esi<5;++g_esi) {
        if (g_esi==4) {
            MEM32(f+24)=24;
            MEM32(f+28)=40;
        }
        g_eax=behavior_word(FC_DRAW_CURSOR);
        g_ecx+=8;
        g_edx=g_eax+FC_DRAW_PACKET_BYTES;
        behavior_store(FC_DRAW_CURSOR,g_edx);
        behavior_store8(g_eax+26,MEM8(f+24));
        behavior_store(g_eax,0);
        behavior_store8(g_eax+4,0x3d);
        behavior_store8(g_eax+6,1);
        behavior_store8(g_eax+25,g_esi==4?16:64);
        behavior_store8(g_eax+27,MEM8(f+28));
        for (unsigned j=0;j<4;++j) {
            uint32_t v=behavior_half(g_ecx-12+2*j);
            if (!j) g_edx=behavior_lo(g_edx,v+g_ebp)*2;
            else g_edx=behavior_lo(g_edx,v*2);
            behavior_store16(g_eax+40+2*j,g_edx);
        }
    }
    player_sub(g_esi,5);
    g_ebx=MEM32(f+20);
}

static void radar_players(uint32_t f) {
    g_ebx=behavior_al(g_ebx,32);
    for (g_esi=PC_PLAYER_ACTORS;g_esi<PC_PLAYER_ACTORS+8;g_esi+=4) {
        g_eax=behavior_word(g_esi);
        if (!g_eax) break;
        unsigned flags=behavior_byte(g_eax+36);
        if (flags&32) continue;
        player_flags(FK_NARROW(FK_TEST,24),flags<<24,32u<<24,0);
        uint32_t x=behavior_word(g_eax+80);
        g_edx=behavior_word(g_eax+88);
        g_eax=f+28;
        g_ecx=f+24;
        BEHAVIOR_INVOKE(f,0x44a7c3,FC_ENTRY(fc_guest_radarmap),g_ecx,g_eax,g_edx,x);
        g_eax=MEM32(f+24);
        player_add(g_eax,g_ebp);
        MEM32(f+24)=g_eax+=g_ebp;
        g_ecx=2*MEM32(f+28)+6;
        g_edx=2*g_eax+6;
        BEHAVIOR_INVOKE(f,0x44a7ee,FC_ENTRY(fc_guest_meterpanel),65535,g_edx,g_ecx,4,4,0);
    }
    g_eax=behavior_word(0x511fd8);
    if (!g_eax) return;
    g_ecx=behavior_word(PC_SESSION);
    if (behavior_word(g_ecx+PC_SESSION_MODE)!=FC_SESSION_ASSAULT) return;
    player_sub(1,1);
    uint32_t x=behavior_word(g_eax+80);
    g_eax=behavior_word(g_eax+88);
    g_ecx=f+28;
    g_edx=f+24;
    BEHAVIOR_INVOKE(f,0x44a828,FC_ENTRY(fc_guest_radarmap),g_edx,g_ecx,g_eax,x);
    g_eax=MEM32(f+24);
    g_ecx=MEM32(f+28);
    player_add(g_eax,g_ebp);
    MEM32(f+24)=g_eax+=g_ebp;
    g_edx=2*g_ecx+6;
    g_eax=2*g_eax+6;
    BEHAVIOR_INVOKE(f,0x44a853,FC_ENTRY(fc_guest_meterpanel),65535,g_eax,g_edx,4,4,0);
}

static void radar_indicator(uint32_t f) {
    uint32_t x=behavior_i16(g_esi+2)<<9;
    uint32_t z=behavior_i16(g_esi);
    g_ecx=z<<9;
    player_shift(g_ecx,(z>>23)&1);
    g_edx=f+28;
    g_eax=f+24;
    BEHAVIOR_INVOKE(f,0x44a8ad,FC_ENTRY(fc_guest_radarmap),g_eax,g_edx,g_ecx,x);
    g_eax=behavior_word(FC_DRAW_CURSOR);
    unsigned color=behavior_byte(g_ebx+g_edi+168);
    behavior_store(FC_DRAW_CURSOR,g_eax+FC_DRAW_PACKET_BYTES);
    g_edx=MEM32(f+24)+g_ebp;
    g_ecx=behavior_word(RADAR_COLORS+4*(color&31));
    MEM32(f+24)=g_edx;
    behavior_store(g_eax,0);
    behavior_store8(g_eax+4,0x35);
    behavior_store(g_eax+24,g_ecx);
    behavior_store16(g_eax+40,2*g_edx+6);
    g_edx=MEM32(f+28);
    behavior_store(g_eax+44,0x40004);
    g_ecx=2*g_edx+6;
    behavior_store16(g_eax+42,g_ecx);
    g_eax=MEM32(f+20);
}

static void radar_markers(uint32_t f) {
    g_eax=behavior_word(g_ebx+172);
    g_ecx=behavior_al(g_ecx,behavior_byte(g_eax+784));
    if (!(uint8_t)g_ecx) {
        unsigned flags=behavior_byte(g_ebx+36);
        player_flags(FK_NARROW(FK_TEST,24),flags<<24,16u<<24,0);
        if (flags&16) BEHAVIOR_INVOKE(f,0x44a93f,FC_ENTRY(fc_guest_meterpanel),65535,58,58,4,4,0);
        return;
    }
    radar_players(f);
    g_ecx=MEM32(f+20);
    g_edx=behavior_word(g_ecx+172);
    g_ebx=behavior_word(g_edx+768);
    player_test(g_ebx);
    if (!g_ebx) return;
    MEM32(f+20)=g_eax=behavior_word(g_ebx+164);
    player_flags(FK_TEST,g_eax,0x492492,0);
    if (!(g_eax&0x492492)) return;
    g_esi=g_ebx+176;
    for (g_edi=0;g_edi<8;++g_edi) {
        if (g_eax&2) radar_indicator(f);
        MEM32(f+20)=g_eax>>=3;
        g_esi+=4;
    }
    player_sub(g_edi,8);
}

void fc_guest_radarframe(void) {
    uint32_t f=g_esp-16;
    g_eax=MEM32(f+24);
    behavior_save(g_esp);
    g_ecx=behavior_word(g_eax);
    behavior_store(0x4a2c3c,g_ecx);
    g_edx=behavior_word(g_eax+8);
    g_eax=MEM32(f+28);
    behavior_store(0x4a2c38,g_edx);
    g_ecx=behavior_word(g_eax);
    g_edx=behavior_word(g_eax+8);
    BEHAVIOR_INVOKE(f,0x44a5d4,FC_ENTRY(fc_guest_coarse),g_edx,g_ecx);
    g_ecx=g_eax<<4;
    player_sub(0xfffffc00u,g_ecx);
    g_eax=0xfffffc00u-g_ecx;
    BEHAVIOR_INVOKE(f,0x44a5f3,FC_ENTRY(fc_guest_sincos),g_eax,0x4a2c44,0x4a2c40);
    g_ebx=MEM32(f+20);
    g_eax=behavior_word(g_ebx+172);
    g_ebp=(behavior_byte(g_eax+PC_PLAYER_INDEX)==1 && behavior_byte(PC_SPLIT))?100:0;
    if (behavior_byte(g_eax+784)) radar_flat_frame(f);
    else radar_textured_frame();
    radar_markers(f);
    behavior_return(f+16);
}

void fc_guest_resume_radarframe_0(void) {
    uint32_t f=g_esp;
    radar_markers(f);
    behavior_return(f+16);
}

#include "math/native_vector.h"

static const FcTerrainFields radar_fields={behavior_read,behavior_write};
enum RadarPhase {
    MAP_NEXT, MAP_NW, MAP_NE, MAP_SW, MAP_SE, MAP_QUAD, MAP_LAST_Y, MAP_SURFACE,
    MAP_FLAT, MAP_RESET, MAP_COUNT, MAP_DONE, MAP_SHADE, MAP_RGB, MAP_LIGHT,
    MAP_THIRD, MAP_LIGHT_QUAD
};

static enum RadarPhase radar_shape(uint32_t f) {
    g_edi=behavior_word(g_edx);
    MEM32(f+36)=g_edx+=4;
    g_eax=(g_edi>>15)&127;
    if (g_eax>70) return MAP_DONE;
    g_ebp=0;
    for (unsigned i=0;i<4;++i) {
        unsigned offset=behavior_byte(FC_TERRAIN_SHAPES+4*g_eax+i);
        g_ebp+=behavior_i8(g_ebx+offset);
    }
    unsigned shape=behavior_byte(0x48c7c8+g_eax)>>3;
    if (shape>4) return MAP_SURFACE;
    FC_SWITCH(0x4526d4+4*shape);
    return (enum RadarPhase)(MAP_NW+shape);
}

static void radar_shape_xy(uint32_t f,enum RadarPhase phase) {
    uint16_t xy[8];
    unsigned pairs=fc_radar_vertices(g_ecx,g_esi,phase-MAP_NW,xy);
    for (unsigned i=0;i<2*pairs;++i) MEM16(f+48+2*i)=xy[i];
}

static enum RadarPhase radar_surface(uint32_t f) {
    static const enum RadarPhase shading[8]={
        MAP_FLAT,MAP_FLAT,MAP_SHADE,MAP_SHADE,MAP_RGB,MAP_RGB,MAP_LIGHT,MAP_LIGHT_QUAD
    };
    g_eax=behavior_word(FC_DRAW_CURSOR);
    uint32_t section=MEM32(f+72);
    behavior_store(FC_DRAW_CURSOR,g_eax+FC_DRAW_PACKET_BYTES);
    behavior_store(g_eax,1024-g_ebp);
    FcTerrainFace face=fc_terrain_face(&radar_fields,section,g_edi);
    behavior_store8(g_eax+6,1);
    g_esi=behavior_half(face.material);
    MEM32(f+20)=face.material;
    uint32_t uv=fc_terrain_uv(&radar_fields,face.uv,g_esi);
    for (unsigned i=0;i<8;++i)
        behavior_store16(g_eax+40+2*i,(uint32_t)MEM16(f+48+2*i)<<2);
    g_edi=g_esi;
    g_ebp=fc_terrain_sheet(&radar_fields,g_edi);
    g_ecx=g_esi>>13;
    MEM32(f+44)=g_ebx=g_ecx&1;
    g_edx=fc_terrain_texture(&radar_fields,g_eax,g_ebp,uv,3+g_ebx);
    FC_SWITCH(0x4526e8+4*g_ecx);
    return shading[g_ecx];
}

static void radar_style(unsigned style) {
    fc_terrain_bind(&radar_fields,g_eax,g_ebp,fc_terrain_style(g_esi,style,g_ecx));
}

static void radar_intensity(uint32_t f,int flat) {
    radar_style(flat?FC_TERRAIN_FLAT:FC_TERRAIN_INDEXED);
    if (flat) {
        g_edx=g_esi>>2;
        g_edx=behavior_al(g_edx,g_edx<<2);
        behavior_store8(g_eax+24,g_edx);
    } else {
        unsigned packed=(g_esi<<16)|behavior_half(MEM32(f+20)+2);
        g_edx=fc_terrain_levels(&radar_fields,g_eax,packed);
        if (g_ebx) behavior_store8(g_eax+36,packed<<2);
    }
}

static void radar_palette_point(uint32_t f,unsigned k,unsigned index) {
    g_edx=behavior_half(g_ebp+2*index);
    FcTerrainColor color=fc_terrain_color((uint16_t)g_edx);
    MEM32(f+76)=color.mask;
    if (k==1 || k==2) MEM32(f+16)=color.shift;
    MEM32(f+(k==0?16:(k==3?44:40)))=color.green;
    uint32_t dest=g_eax+25+4*k;
    behavior_store8(dest,color.r);
    behavior_store8(dest+1,color.g);
    g_edx=behavior_al(g_edx,color.b);
    behavior_store8(dest+2,color.b);
}

static void radar_palette(uint32_t f) {
    radar_style(FC_TERRAIN_RGB);
    g_ebp=behavior_word(MEM32(f+72));
    radar_palette_point(f,0,g_esi&255);
    uint32_t table=MEM32(f+20);
    unsigned pair=behavior_half(table+2);
    radar_palette_point(f,1,pair>>8);
    radar_palette_point(f,2,pair&255);
    if (MEM32(f+44)) radar_palette_point(f,3,behavior_half(table+4)>>8);
}

static unsigned radar_light_value(uint32_t cell) {
    return behavior_byte(FC_TERRAIN_LIGHTS+cell);
}

static void radar_light_triangle(uint32_t f) {
    radar_style(FC_TERRAIN_LIGHT_TRIANGLE);
    uint32_t tile=MEM32(f+24);
    FcTerrainCell cell=fc_terrain_cell(tile);
    g_edx=g_edi&7;
    g_esi=cell.row;
    g_ebp=cell.right;
    g_edi=cell.below;
    behavior_store8(g_eax+24,radar_light_value(fc_terrain_first(g_edx,tile,cell)));
    g_ecx=radar_light_value(fc_terrain_third(g_edx,g_edi,cell.column,g_ebp));
}

static void radar_light_finish(void) {
    behavior_store8(g_eax+32,g_ecx);
    int lower=fc_terrain_lower_middle(g_edx);
    uint32_t light=radar_light_value(g_ebp|(lower?g_edi:g_esi));
    if (lower) g_edx=behavior_al(g_edx,light);
    behavior_store8(g_eax+28,light);
}

static void radar_light_quad(uint32_t f) {
    radar_style(FC_TERRAIN_LIGHT_QUAD);
    uint32_t tile=MEM32(f+24);
    FcTerrainCell cell=fc_terrain_cell(tile);
    fc_terrain_top(&radar_fields,g_eax,tile,cell);
    g_edx=fc_terrain_bottom(&radar_fields,g_eax,cell);
}

static void radar_cell_run(uint32_t f,enum RadarPhase phase) {
    for (;;) {
        switch (phase) {
        case MAP_NEXT:
            g_edx=MEM32(f+36);
            g_ebx=MEM32(f+32);
            phase=radar_shape(f);
            break;
        case MAP_NW: case MAP_NE: case MAP_SW: case MAP_SE: case MAP_QUAD:
            radar_shape_xy(f,phase);
            phase=MAP_SURFACE;
            break;
        case MAP_LAST_Y:
            MEM16(f+58)=g_esi;
            phase=MAP_SURFACE;
            break;
        case MAP_SURFACE:
            phase=radar_surface(f);
            break;
        case MAP_FLAT: case MAP_SHADE:
            radar_intensity(f,phase==MAP_FLAT);
            phase=MAP_RESET;
            break;
        case MAP_RGB:
            radar_palette(f);
            phase=MAP_RESET;
            break;
        case MAP_LIGHT:
            radar_light_triangle(f);
            phase=MAP_THIRD;
            break;
        case MAP_THIRD:
            radar_light_finish();
            phase=MAP_RESET;
            break;
        case MAP_LIGHT_QUAD:
            radar_light_quad(f);
            phase=MAP_RESET;
            break;
        case MAP_RESET:
            g_esi=MEM32(f+84);
            g_ecx=MEM32(f+80);
            phase=MAP_COUNT;
            break;
        case MAP_COUNT:
            g_eax=--MEM32(f+28);
            phase=(int32_t)g_eax>0?MAP_NEXT:MAP_DONE;
            break;
        case MAP_DONE:
            behavior_return(f+16);
            player_add(f+16,52);
            g_esp=f+72;
            return;
        }
    }
}

void fc_guest_radartile(void) {
    uint32_t f=g_esp-68;
    behavior_save(f+16);
    uint32_t section=MEM32(f+72),tile=MEM32(f+76);
    uint32_t position=tile+fc_shift_signed(tile,4)+4;
    MEM32(f+24)=tile;
    MEM32(f+32)=g_ebx=section+3*position;
    unsigned descriptor=behavior_half(section+2*tile+0x3cc);
    MEM32(f+80)=g_ecx=fc_shift_signed(MEM32(f+80),15);
    MEM32(f+84)=g_esi=fc_shift_signed(MEM32(f+84),15);
    g_edx=section+0x5d0+(descriptor>>4);
    MEM32(f+28)=g_eax=descriptor&15;
    radar_cell_run(f,g_eax?radar_shape(f):MAP_DONE);
}

void fc_guest_resume_radartile_0(void) { radar_cell_run(g_esp,MAP_NEXT); }
void fc_guest_resume_radartile_1(void) { radar_cell_run(g_esp,MAP_NW); }
void fc_guest_resume_radartile_2(void) { radar_cell_run(g_esp,MAP_NE); }
void fc_guest_resume_radartile_3(void) { radar_cell_run(g_esp,MAP_SW); }
void fc_guest_resume_radartile_4(void) { radar_cell_run(g_esp,MAP_SE); }
void fc_guest_resume_radartile_5(void) { radar_cell_run(g_esp,MAP_QUAD); }
void fc_guest_resume_radartile_6(void) { radar_cell_run(g_esp,MAP_LAST_Y); }
void fc_guest_resume_radartile_7(void) { radar_cell_run(g_esp,MAP_SURFACE); }
void fc_guest_resume_radartile_8(void) { radar_cell_run(g_esp,MAP_FLAT); }
void fc_guest_resume_radartile_9(void) { radar_cell_run(g_esp,MAP_RESET); }
void fc_guest_resume_radartile_10(void) { radar_cell_run(g_esp,MAP_COUNT); }
void fc_guest_resume_radartile_11(void) { radar_cell_run(g_esp,MAP_DONE); }
void fc_guest_resume_radartile_12(void) { radar_cell_run(g_esp,MAP_SHADE); }
void fc_guest_resume_radartile_13(void) { radar_cell_run(g_esp,MAP_RGB); }
void fc_guest_resume_radartile_14(void) { radar_cell_run(g_esp,MAP_LIGHT); }
void fc_guest_resume_radartile_15(void) { radar_cell_run(g_esp,MAP_THIRD); }
void fc_guest_resume_radartile_16(void) { radar_cell_run(g_esp,MAP_LIGHT_QUAD); }
