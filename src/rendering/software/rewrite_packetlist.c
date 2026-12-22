/* One linked list for depth roots, view controls and drawable objects.
   Bounding boxes are evaluated in the original coordinates and again
   after projection, before the packet's signed halfwords are changed. */
#include "core/play_session.h"
#include "rewrite_drawpacket_frame.h"

/* Saved entries follow the original walk, including one entry per scale.
   The first four local words are shared with the projection and line calls. */
enum PacketStep {
    PK_BEGIN, PK_READ, PK_VERTEX_X, PK_VERTEX_Y, PK_ADVANCE, PK_BOUNDS,
    PK_PROJECT, PK_MATERIAL=PK_PROJECT+10, PK_RECOLOURED,
    PK_CLIP, PK_POINT, PK_LINE, PK_TRIANGLE, PK_QUAD, PK_SPRITE,
    PK_POP, PK_RELOAD, PK_LINK
};
enum {
    PK_TOP_INDEX=4, PK_FIRST_X=8, PK_CURSOR_Y=12, PK_FIRST_Y=16,
    PK_RIGHT=640*4, PK_BOTTOM=480*4, PK_EXTENT_LIMIT=3999
};

/* A visible edge can collapse when converted to whole pixels. Keep the
   scale-specific register values even when we reject the packet here. */
static int project_bounds(uint32_t sp,FcDpProjection projection) {
    uint32_t left=fc_dp_project(g_ecx,projection);
    uint32_t right=fc_dp_project(g_esi,projection);
    uint32_t top=fc_dp_project(g_ebp,projection);
    uint32_t bottom=fc_dp_project(g_ebx,projection);
    switch (projection.scale) {
    case 1: case 5: case 6:
        g_edx=left;
        g_ecx=right;
        g_eax=top;
        break;
    case 2:
        g_eax=fc_dp_asr(g_ebx,2);
        g_edx=fc_dp_asr(g_ebp,2);
        g_ecx=left;
        g_esi=right;
        break;
    case 3: case 7:
        g_ecx=left;
        g_esi=right;
        g_eax=g_ebp>>31;
        g_edx=top;
        break;
    case 8:
        MEM32(sp-PK_FIRST_X)=left;
        g_ecx=right;
        g_edx=0u-(g_ebp>>31);
        g_esi=fc_dp_asr(g_esi,4);
        g_eax=top;
        break;
    default:
        g_ecx=left;
        g_esi=right;
        break;
    }
    g_ebp=top;
    g_ebx=bottom;
    if ((int32_t)g_edi>=2) {
        player_sub(left,right);
        if ((int32_t)left>=(int32_t)right) return 0;
        player_sub(top,bottom);
        if ((int32_t)top>=(int32_t)bottom) return 0;
    }
    return 1;
}

/* Each scale leaves its cursor or last coordinate in different
   registers. The final vertex decrement preserves the previous carry. */
static void finish_projection(unsigned mode,uint32_t next_xy,uint32_t raw_y,uint32_t projected_y) {
    uint32_t carry;
    switch (mode) {
    case 1: case 5: case 6:
        g_eax=next_xy;
        g_ecx=raw_y;
        g_edx=projected_y;
        carry=((raw_y+fc_dp_asr(raw_y,mode==6?1:2))>>(mode==1?2:1))&1;
        break;
    case 2:
        g_ecx=next_xy;
        g_eax=projected_y;
        g_edx=fc_dp_asr(raw_y,2);
        carry=((raw_y-g_edx)>>1)&1;
        break;
    case 3: case 7:
        g_ecx=next_xy+2;
        g_eax=raw_y>>31;
        g_edx=projected_y;
        carry=g_eax && !projected_y;
        break;
    case 8: {
        g_ecx=next_xy+2;
        g_edx=0u-(raw_y>>31);
        g_esi=fc_dp_ax(g_esi,fc_dp_asr(raw_y,4));
        uint32_t half=(uint32_t)((int32_t)raw_y/2);
        g_eax=half-g_esi;
        carry=half<g_esi;
        break;
    }
    default:
        g_eax=next_xy+2;
        carry=g_eax<4;
    }
    dp_dec(1,carry);
}

static int project_packet(uint32_t sp,unsigned mode) {
    FcDpProjection projection=fc_dp_projection(mode);
    if (!project_bounds(sp,projection)) return 0;
    player_test(g_edi);
    if ((int32_t)g_edi<=0) return 1;

    /* Scale 8 reuses the saved X pointer for the left edge. Recover
       the cursor from the slot used by the active scale. */
    int use_x=mode==1 || mode==2 || mode==5 || mode==6;
    uint32_t xy=use_x?MEM32(sp-PK_FIRST_X):MEM32(sp-PK_FIRST_Y)-2;
    uint32_t raw_y,projected_y;
    do {
        /* Store X before reading Y, including on an unaligned packet. */
        dp_store16(xy,fc_dp_project(dp_i16(xy),projection));
        raw_y=dp_i16(xy+2);
        projected_y=fc_dp_project(raw_y,projection);
        dp_store16(xy+2,projected_y);
        xy+=4;
    } while (--g_edi);
    finish_projection(mode,xy,raw_y,projected_y);
    return 1;
}

static int packet_desaturate(uint32_t sp) {
    g_esi=MEM32(sp+4);
    uint32_t level=dp_byte(g_esi+4)&0x70;
    g_ecx=fc_dp_al(g_ecx,level);
    if (level==0x20) {
        g_eax=dp_word(g_esi+16);
        g_edx=(dp_byte(g_esi+24)>>2)*512;
        g_eax+=g_edx;
        dp_store(g_esi+16,g_eax);
    }
    g_eax=fc_dp_al(g_eax,dp_byte(0x511f78));
    if (!(uint8_t)g_eax) return 0;
    uint32_t style=dp_byte(g_esi+4);
    g_eax=fc_dp_al(g_eax,style);
    g_ecx=fc_dp_al(g_ecx,style&7);
    if ((style&7)>=5) return 0;
    g_edx=fc_dp_al(g_edx,style&0x80);
    if (!(style&0x80)) return 0;
    g_eax=fc_dp_al(g_eax,style&0x70);
    if ((uint8_t)g_eax==0x30) {
        uint32_t r=dp_byte(g_esi+25);
        uint32_t g=dp_byte(g_esi+26);
        uint32_t b=dp_byte(g_esi+27);
        g_edi=r+g;
        uint32_t luma=fc_dp_luma(r,g,b);
        g_ecx=dp_word(g_esi+16);
        g_edx=(dp_byte(g_esi+4)&0xaf)|0x20;
        dp_store8(g_esi+24,luma);
        g_eax=((luma>>2)-32)*512;
        player_add(g_ecx,g_eax);
        g_ecx+=g_eax;
        dp_store8(g_esi+4,g_edx);
        dp_store(g_esi+16,g_ecx);
        return 1;
    }
    if ((uint8_t)g_eax!=0x50) return 0;
    uint32_t vertex=g_esi+26;
    for (unsigned i=0;i<4;i++,vertex+=4) {
        g_esi=dp_byte(vertex);
        uint32_t r=dp_byte(vertex-1);
        uint32_t b=dp_byte(vertex+1);
        g_edi=g_esi+r;
        dp_store8(vertex-2,fc_dp_luma(r,g_esi,b));
    }
    MEM32(sp-PK_FIRST_X)=0;
    g_edx=0;
    g_eax=MEM32(sp+4);
    dp_store8(g_eax+4,(dp_byte(g_eax+4)&0xcf)|0x40);
    g_ecx=dp_word(g_eax+16);
    player_add(g_ecx,0xffffc000);
    g_ecx-=16384;
    dp_store(g_eax+16,g_ecx);
    return 1;
}

/* Clip and sprite commands take the material path directly. A zero
   command is a link with no drawing work. Only kinds 1..4 have bounds. */
static enum PacketStep read_packet(uint32_t sp) {
    DP_AT(0x40cc43);
    g_eax=fc_dp_al(g_eax,dp_byte(g_edx+FC_DRAW_COMMAND));
    dp_test8(g_eax,g_eax);
    if (!(uint8_t)g_eax) return PK_LINK;
    g_edi=g_eax&=7;
    player_sub(g_edi,1);
    if (!g_edi) return PK_MATERIAL;
    player_sub(g_edi,4);
    if (g_edi>4) return PK_MATERIAL;
    g_esi=g_ecx=dp_i16(fc_draw_x(g_edx,0));
    g_ebp=g_ebx=dp_i16(fc_draw_y(g_edx,0));
    MEM32(sp-PK_TOP_INDEX)=0;
    MEM32(sp-PK_FIRST_X)=fc_draw_x(g_edx,0);
    MEM32(sp-PK_FIRST_Y)=fc_draw_y(g_edx,0);
    g_eax=1;
    player_sub(g_edi,1);
    if (g_edi==1) return PK_BOUNDS;
    player_add(g_edx,DP_XY+6);
    g_edx=fc_draw_y(g_edx,1);
    MEM32(sp-PK_CURSOR_Y)=g_edx;
    return PK_VERTEX_X;
}

/* EAX indexes the current vertex. Keep the first minimum Y on ties.
   A saved entry may already have consumed X or both coordinates. */
static void extend_packet_bounds(uint32_t sp,enum PacketStep step) {
    if (step==PK_VERTEX_Y) goto read_y;
    if (step==PK_ADVANCE) goto advance;
    do {
        DP_AT(0x40cc97);
        g_edx=dp_i16(MEM32(sp-PK_CURSOR_Y)-2);
        player_sub(g_edx,g_ecx);
        if ((int32_t)g_edx<(int32_t)g_ecx) g_ecx=g_edx;
        else {
            player_sub(g_edx,g_esi);
            if ((int32_t)g_edx>(int32_t)g_esi) g_esi=g_edx;
        }
read_y:
        DP_AT(0x40ccad);
        g_edx=dp_i16(MEM32(sp-PK_CURSOR_Y));
        player_sub(g_edx,g_ebp);
        if ((int32_t)g_edx<(int32_t)g_ebp) {
            g_ebp=g_edx;
            MEM32(sp-PK_TOP_INDEX)=g_eax;
        } else {
            player_sub(g_edx,g_ebx);
            if ((int32_t)g_edx>(int32_t)g_ebx) g_ebx=g_edx;
        }
advance:
        DP_AT(0x40ccc6);
        g_edx=MEM32(sp-PK_CURSOR_Y)+4;
        ++g_eax;
        MEM32(sp-PK_CURSOR_Y)=g_edx;
        player_sub(g_eax,g_edi);
    } while ((int32_t)g_eax<(int32_t)g_edi);
}

/* In quarter pixels, the right and bottom screen edges are exclusive.
   Polygon bounds also need positive width and height. Clamp the bottom
   before testing height. Width uses the untrimmed horizontal extent. */
static int packet_in_view(void) {
    DP_AT(0x40ccd6);
    player_test(g_ebx);
    if ((int32_t)g_ebx<0) return 0;
    player_sub(g_ebp,PK_BOTTOM);
    if ((int32_t)g_ebp>=PK_BOTTOM) return 0;
    player_test(g_esi);
    if ((int32_t)g_esi<0) return 0;
    player_sub(g_ecx,PK_RIGHT);
    if ((int32_t)g_ecx>=PK_RIGHT) return 0;
    if ((int32_t)g_edi<=2) return 1;

    player_sub(g_ebp,g_ebx);
    if ((int32_t)g_ebp>=(int32_t)g_ebx) return 0;
    player_sub(g_ecx,g_esi);
    if ((int32_t)g_ecx>=(int32_t)g_esi) return 0;
    if ((int32_t)g_ebx>PK_BOTTOM) g_ebx=PK_BOTTOM;
    g_eax=g_ebx-g_ebp;
    player_sub(g_eax,PK_EXTENT_LIMIT);
    if ((int32_t)g_eax>=PK_EXTENT_LIMIT) return 0;
    g_edx=g_esi-g_ecx;
    player_sub(g_edx,PK_EXTENT_LIMIT);
    return (int32_t)g_edx<PK_EXTENT_LIMIT;
}

static enum PacketStep prepare_vertices(uint32_t sp,enum PacketStep step) {
    unsigned mode;
    if (step<PK_PROJECT) {
        if (step!=PK_BOUNDS) extend_packet_bounds(sp,step);
        if (!packet_in_view()) return PK_RELOAD;
        g_eax=dp_word(DP_SCALE);
        player_sub(g_eax,9);
        if (g_eax>9) return PK_MATERIAL;
        mode=g_eax;
    } else {
        mode=step-PK_PROJECT;
    }
    return project_packet(sp,mode)?PK_MATERIAL:PK_RELOAD;
}

static void raster_packet(uint32_t sp,enum PacketStep step) {
    if (step==PK_MATERIAL) {
        DP_AT(0x40d1ce);
        if (packet_desaturate(sp)) step=PK_RECOLOURED;
    }
    if (step==PK_RECOLOURED) {
        DP_AT(0x40d2d2);
        g_esi=MEM32(sp+4);
    }
    if (step<PK_CLIP) {
        g_ecx=fc_dp_al(g_ecx,dp_byte(g_esi+FC_DRAW_COMMAND));
        g_eax=g_ecx&7;
        player_sub(g_eax,6);
        if (g_eax>6) return;
        /* The two sprite encodings share a handler. */
        step=g_eax>=5?PK_SPRITE:(enum PacketStep)(PK_CLIP+g_eax);
    }
    switch (step) {
    case PK_CLIP:
        DP_AT(0x40d2ee);
        g_edx=MEM32(sp+4);
        MEM32(sp-36)=g_edx;
        dp_child(0x40d2f3,FC_ENTRY(fc_guest_packetclip),sp-36,0);
        break;
    case PK_POINT:
        DP_AT(0x40d2fa);
        g_eax=MEM32(sp+4);
        MEM32(sp-36)=g_eax;
        dp_child(0x40d2ff,FC_ENTRY(fc_guest_packetpoint),sp-36,0);
        break;
    case PK_LINE:
        DP_AT(0x40d306);
        g_ecx=MEM32(sp-PK_TOP_INDEX);
        g_edx=MEM32(sp+4);
        DP_INVOKE(sp-32,0x40d312,FC_ENTRY(fc_guest_drawline),g_edx,g_ecx,g_ebp,g_ebx);
        return;
    case PK_TRIANGLE:
        DP_AT(0x40d31c);
        g_eax=MEM32(sp-PK_TOP_INDEX);
        g_ecx=MEM32(sp+4);
        DP_INVOKE(sp-32,0x40d32a,FC_ENTRY(fc_guest_packetpoly),g_ecx,g_eax,g_ebp,g_ebx,3);
        return;
    case PK_QUAD:
        DP_AT(0x40d334);
        g_edx=MEM32(sp-PK_TOP_INDEX);
        g_eax=MEM32(sp+4);
        DP_INVOKE(sp-32,0x40d342,FC_ENTRY(fc_guest_packetpoly),g_eax,g_edx,g_ebp,g_ebx,4);
        return;
    case PK_SPRITE:
        DP_AT(0x40d34c);
        dp_test8(g_ecx,0x80);
        if (g_ecx&0x80) {
            g_ecx=MEM32(sp+4);
            MEM32(sp-36)=g_ecx;
            dp_child(0x40d356,FC_ENTRY(fc_guest_packetrect),sp-36,0);
        } else {
            g_edx=MEM32(sp+4);
            MEM32(sp-36)=g_edx;
            dp_child(0x40d362,FC_ENTRY(fc_guest_drawbox),sp-36,0);
        }
        break;
    case PK_POP: break;
    default: return;
    }
    /* Clip, point and sprite calls leave one pointer on the stack. */
    DP_AT(0x40d367);
    player_add(g_esp,4);
    g_esp+=4;
}

static void draw_packets(enum PacketStep step) {
    uint32_t sp=g_esp+(step==PK_BEGIN?0:step==PK_POP?36:32);
    if (step==PK_BEGIN) {
        g_edx=MEM32(sp+4);
        player_sub(sp,16);
        dp_save(sp-16);
        g_ebx=MEM32(sp+4);
        g_ebp=MEM32(sp+4);
        step=PK_READ;
    }
    do {
        if (step==PK_READ) step=read_packet(sp);
        if (step<PK_MATERIAL) step=prepare_vertices(sp,step);
        if (step<PK_RELOAD) raster_packet(sp,step);
        /* A link-only record still has the packet in EDX. A draw can
           change the link, so always follow the live word afterwards. */
        if (step!=PK_LINK) {
            DP_AT(0x40d36a);
            g_edx=MEM32(sp+4);
        }
        DP_AT(0x40d36e);
        g_edx=dp_word(g_edx);
        player_test(g_edx);
        MEM32(sp+4)=g_edx;
        step=PK_READ;
    } while (g_edx);
    dp_load(sp-16);
    player_add(sp-16,16);
    g_esp=sp+4;
}
void fc_guest_drawpackets(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_draw(MEM32(g_esp+4));
#endif
    draw_packets(PK_BEGIN);
}
void fc_guest_resume_drawpackets_0(void) { draw_packets(PK_READ); }
void fc_guest_resume_drawpackets_1(void) { draw_packets(PK_VERTEX_X); }
void fc_guest_resume_drawpackets_2(void) { draw_packets(PK_VERTEX_Y); }
void fc_guest_resume_drawpackets_3(void) { draw_packets(PK_ADVANCE); }
void fc_guest_resume_drawpackets_4(void) { draw_packets(PK_BOUNDS); }
void fc_guest_resume_drawpackets_5(void) { draw_packets(PK_PROJECT+0); }
void fc_guest_resume_drawpackets_6(void) { draw_packets(PK_PROJECT+1); }
void fc_guest_resume_drawpackets_7(void) { draw_packets(PK_PROJECT+2); }
void fc_guest_resume_drawpackets_8(void) { draw_packets(PK_PROJECT+3); }
void fc_guest_resume_drawpackets_9(void) { draw_packets(PK_PROJECT+4); }
void fc_guest_resume_drawpackets_10(void) { draw_packets(PK_PROJECT+5); }
void fc_guest_resume_drawpackets_11(void) { draw_packets(PK_PROJECT+6); }
void fc_guest_resume_drawpackets_12(void) { draw_packets(PK_PROJECT+7); }
void fc_guest_resume_drawpackets_13(void) { draw_packets(PK_PROJECT+8); }
void fc_guest_resume_drawpackets_14(void) { draw_packets(PK_PROJECT+9); }
void fc_guest_resume_drawpackets_15(void) { draw_packets(PK_MATERIAL); }
void fc_guest_resume_drawpackets_16(void) { draw_packets(PK_RECOLOURED); }
void fc_guest_resume_drawpackets_17(void) { draw_packets(PK_CLIP); }
void fc_guest_resume_drawpackets_18(void) { draw_packets(PK_POINT); }
void fc_guest_resume_drawpackets_19(void) { draw_packets(PK_LINE); }
void fc_guest_resume_drawpackets_20(void) { draw_packets(PK_TRIANGLE); }
void fc_guest_resume_drawpackets_21(void) { draw_packets(PK_QUAD); }
void fc_guest_resume_drawpackets_22(void) { draw_packets(PK_SPRITE); }
void fc_guest_resume_drawpackets_23(void) { draw_packets(PK_POP); }
void fc_guest_resume_drawpackets_24(void) { draw_packets(PK_RELOAD); }
void fc_guest_resume_drawpackets_25(void) { draw_packets(PK_LINK); }
