/* Convex faces, crossed or concave quads, and the software polygon
   work area. Keep complete original indices even on reversed winding. */
#include "rewrite_drawpacket_frame.h"
#include "platform/rewrite_desktop.h"

void fc_guest_splitquad(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_esi=MEM32(sp+4);
    /* Temporarily draw 0/1/3 and 3/1/2. Restore the overwritten XY
       and UV pairs, retaining any other writes made by the two children. */
    g_eax=dp_word(g_esi+52);
    g_ecx=fc_dp_ax(g_ecx,dp_half(g_esi+14));
    g_edi=dp_word(g_esi+48);
    g_ebx=fc_dp_ax(g_ebx,dp_half(g_esi+12));
    dp_store(g_esi+48,g_eax);
    dp_store16(g_esi+12,g_ecx);
    DP_INVOKE(sp-12,0x4101ed,FC_ENTRY(fc_guest_boundtriangle),g_esi);
    g_edx=dp_word(g_esi+52);
    g_eax=fc_dp_ax(g_eax,dp_half(g_esi+14));
    dp_store(g_esi+48,g_edi);
    g_edi=dp_word(g_esi+40);
    dp_store16(g_esi+12,g_ebx);
    g_ebx=fc_dp_ax(g_ebx,dp_half(g_esi+8));
    dp_store(g_esi+40,g_edx);
    dp_store16(g_esi+8,g_eax);
    DP_INVOKE(sp-12,0x410212,FC_ENTRY(fc_guest_boundtriangle),g_esi);
    dp_store(g_esi+40,g_edi);
    dp_store16(g_esi+8,g_ebx);
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_boundtriangle(void) {
    uint32_t sp=g_esp;
    dp_save(sp-4);
    g_edx=MEM32(sp+4);
    g_ebx=g_ebp=dp_i16(g_edx+40);
    g_edi=g_esi=dp_i16(g_edx+42);
    MEM32(sp-4)=0;
    g_edx+=46;
    for (g_ecx=1;g_ecx<3;++g_ecx,g_edx+=4) {
        uint32_t x=dp_i16(g_edx-2);
        if ((int32_t)x<(int32_t)g_ebp) g_ebp=x;
        if ((int32_t)x>(int32_t)g_ebx) g_ebx=x;
        g_eax=dp_i16(g_edx);
        if ((int32_t)g_eax<(int32_t)g_esi) {
            g_esi=g_eax;
            MEM32(sp-4)=g_ecx;
        }
        if ((int32_t)g_eax>(int32_t)g_edi) g_edi=g_eax;
    }
    player_test(g_edi);
    if ((int32_t)g_edi<0) goto done;
    player_sub(g_esi,g_edi);
    if ((int32_t)g_esi>=(int32_t)g_edi) goto done;
    player_test(g_ebx);
    if ((int32_t)g_ebx<0) goto done;
    player_sub(g_ebx,g_ebp);
    if ((int32_t)g_ebx<=(int32_t)g_ebp) goto done;
    uint32_t width=dp_word(DP_WIDTH);
    player_sub(g_ebp,width);
    if ((int32_t)g_ebp>=(int32_t)width) goto done;
    g_eax=dp_word(DP_HEIGHT);
    player_sub(g_esi,g_eax);
    if ((int32_t)g_esi>=(int32_t)g_eax) goto done;
    player_sub(g_edi,g_eax);
    if ((int32_t)g_edi>(int32_t)g_eax) g_edi=g_eax;
    g_eax=MEM32(sp-4);
    g_ecx=MEM32(sp+4);
    DP_INVOKE(sp-20,0x4102b6,FC_ENTRY(fc_guest_packetpoly),g_ecx,g_eax,g_esi,g_edi,3);
done:
    dp_load(sp-4);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

static uint32_t packet_reverse(uint32_t packet,uint32_t count) {
    uint32_t xy=packet+DP_XY;
    int32_t x1=(int32_t)dp_i16(xy+4);
    int32_t y1=(int32_t)dp_i16(xy+6);
    int32_t x0=(int32_t)dp_i16(xy);
    int32_t y0=(int32_t)dp_i16(xy+2);
    int32_t x2=(int32_t)dp_i16(xy+8);
    int32_t y2=(int32_t)dp_i16(xy+10);
    unsigned single=0;
#if FC_DRAWPACKET_ORIGINAL
    single=(g_fpu_cw&0x300u)==0;
#endif
    /* Preserve the first triangle's signed area in the polygon frame. */
    uint32_t area=fc_dp_orientation(x0,y0,x1,y1,x2,y2,single);
    MEM32(g_ebp-32)=area;
    uint32_t reverse=area>>31;

    /* A ramp wall can end in a point. Its first two corners coincide,
       so the sign of zero can flip as the camera turns. For an opaque
       fixed-palette face with the same UV at both corners, use the
       remaining triangle to choose the order of the four vertices. */
    if (count!=4 || x0!=x1 || y0!=y1 || (x1==x2 && y1==y2)) return reverse;
    uint8_t style=dp_byte(packet+FC_DRAW_COMMAND);
    if (!fc_dp_textured(style) || (style&7)!=4) return reverse;
    FcDpMaterial m=fc_dp_material(style,dp_byte(packet+FC_DRAW_FORMAT));
    if (m.bank_mode!=FC_DP_FIXED_BANK || m.blend!=FC_DP_NO_BLEND) return reverse;
    uint32_t uv=dp_half(packet+DP_UV);
    if (uv!=dp_half(packet+DP_UV+2)) return reverse;
    int32_t x3=(int32_t)dp_i16(xy+12);
    int32_t y3=(int32_t)dp_i16(xy+14);
    uint32_t face=fc_dp_orientation(x0,y0,x2,y2,x3,y3,single);
    if (!(face&0x7fffffffu)) return reverse; /* Both triangles have zero area. */
    return face>>31;
}

static inline uint32_t packet_uv(uint32_t address) {
    uint32_t coordinate=dp_byte(address);
    uint32_t bits=dp_word(DP_UV_SCALE);
    float scale;
    memcpy(&scale,&bits,4);
    return fc_dp_fbits((float)coordinate*scale);
}

/* One caller frame supports all four entry points. The material pass
   borrows just the low byte of three arguments. Keep their upper bytes
   and the saved surface visible to callbacks, even when they alias
   the packet itself. */
enum {
    POLY_PACKET=8, POLY_TOP_VERTEX=12, POLY_TOP_Y=16, POLY_BOTTOM_Y=20,
    POLY_COUNT=24
};

static void packet_vertex(uint32_t packet,uint32_t i,uint32_t out) {
    uint32_t uv=fc_draw_uv(packet,i);
    dp_store(out+FC_RASTER_X,dp_i16(fc_draw_x(packet,i)));
    dp_store(out+FC_RASTER_Y,dp_i16(fc_draw_y(packet,i)));
    for (unsigned j=0;j<4;++j) {
        uint32_t colour=dp_byte(fc_draw_colour(packet,i)+j);
        dp_store16(out+FC_RASTER_LEVEL+2*j,fc_dp_lit_channel(colour));
    }
    dp_store(out+FC_RASTER_U,packet_uv(uv));
    dp_store(out+FC_RASTER_V,packet_uv(uv+1));
}

static void packet_vertices(void) {
    uint32_t xy=g_edi+DP_XY;
    uint32_t pixels=dp_word(g_edi+FC_DRAW_PIXELS);
    g_edx=dp_word(DP_FRAME);
    dp_store(FC_RASTER_PIXELS,pixels);
    dp_store(FC_RASTER_PALETTE,dp_word(g_edi+FC_DRAW_PALETTE));
    MEM32(g_ebp-12)=g_edx;
    MEM32(g_ebp-8)=xy;
    MEM32(g_ebp-28)=g_esi;
    uint32_t reverse=packet_reverse(g_edi,g_ebx);
    g_eax=MEM32(g_ebp-4)=0u-reverse;
    if (!g_ebx) {
        player_test(0);
        return;
    }
    uint32_t out=DP_VERTICES;
    for (uint32_t lane=0;lane<g_ebx;++lane,out+=FC_RASTER_VERTEX_BYTES) {
        uint32_t i=reverse?g_ebx-lane-1:lane;
        packet_vertex(g_edi,i,out);
    }
    g_eax=out+FC_RASTER_Y;
    g_esi=reverse?g_edi+DP_UV-1:fc_draw_uv(g_edi,g_ebx)+1;
    MEM32(g_ebp-8)=reverse?g_esi:0;
    MEM32(g_ebp-4)=reverse?0:g_esi;
    dp_dec(1,0);
}

static inline void packet_scan(uint32_t site,recomp_func_t child) {
    uint32_t surface=g_edx;
    g_eax=MEM32(g_ebp+POLY_TOP_Y);
    g_edx=MEM32(g_ebp+POLY_BOTTOM_Y);
    DP_INVOKE(g_esp,site,child,g_edi,g_ecx,g_eax,g_edx,g_ebx,surface);
}
static inline void packet_tinted(uint32_t mode) {
    uint32_t frame=g_esp;
    g_ecx=mode;
    player_add(mode-6,6);
    DP_INVOKE(frame,0x40d905,FC_ENTRY(fc_guest_rasterselect),g_ecx);
    for (unsigned i=0;i<3;++i) {
        g_ecx=dp_byte(g_edi+DP_COLOUR+1+i);
        g_edx=fc_dp_shade(g_ecx);
        dp_store16(DP_VERTICES+FC_RASTER_RED+2*i,g_edx);
    }
    g_eax=127-g_ecx;
    dp_sar(g_ecx>127?127:g_ecx,2);
    DP_INVOKE(frame,0x40d970,FC_ENTRY(fc_guest_rasterpolygon),g_ebx,DP_VERTICES);
}
/* Indexed polygons pass the chosen span worker as the seventh argument.
   The preview has retired the narrow RGB555 destinations. A direct
   restart at 40d9e9 receives its already-selected callback in EAX. */
static inline uint32_t packet_callback(enum FcDpDraw draw) {
    uint32_t wide=dp_byte(DP_WIDE);
    dp_test8(wide,wide);
    if (wide) {
        if (draw==FC_DP_SPAN_NIBBLES) return 0x40dda0;
        if (draw==FC_DP_SPAN_MODULATE) return 0x40e460;
        return 0x40e210;
    }
#if FC_DRAWPACKET_ORIGINAL
    if (draw==FC_DP_SPAN_NIBBLES) return 0x40da10;
    if (draw==FC_DP_SPAN_MODULATE) return 0x40e2f0;
    return 0x40e130;
#else
    if (draw==FC_DP_SPAN_NIBBLES) fc_desktop_reject(0x40d9e4);
    else if (draw==FC_DP_SPAN_MODULATE) fc_desktop_reject(0x40d9b9);
    else fc_desktop_reject(0x40d9cb);
    return 0;
#endif
}

/* Return true only if this polygon still needs a material. Each half
   of a split quad gets its own bounds check and may be rejected. */
static int packet_prepare(void) {
    MEM32(g_esp-4)=g_ebp;
    g_ebp=g_esp-4;
    g_esp=g_ebp-24;
    MEM32(g_ebp-16)=g_ebx;
    MEM32(g_ebp-20)=g_esi;
    MEM32(g_ebp-24)=g_edi;
    g_eax=dp_word(DP_HEIGHT);
    g_ecx=MEM32(g_ebp+POLY_TOP_Y);
    player_sub(g_ecx,g_eax);
    if ((int32_t)g_ecx>=(int32_t)g_eax) return 0;
    if ((int32_t)MEM32(g_ebp+POLY_BOTTOM_Y)>(int32_t)g_eax) MEM32(g_ebp+POLY_BOTTOM_Y)=g_eax;
    g_ebx=MEM32(g_ebp+POLY_COUNT);
    g_ecx=MEM32(g_ebp+POLY_TOP_VERTEX);
    g_edi=MEM32(g_ebp+POLY_PACKET);
    if (g_ebx==4) {
        /* Split if the opposite corner is higher on screen (smaller Y)
           than both adjacent corners. A tie stays a quad. */
        g_edx=dp_i16(fc_draw_y(g_edi,(g_ecx+1)&3));
        g_esi=dp_i16(fc_draw_y(g_edi,(g_ecx-1)&3));
        g_eax=dp_i16(fc_draw_y(g_edi,(g_ecx+2)&3));
        if ((int32_t)g_eax<(int32_t)g_esi && (int32_t)g_eax<(int32_t)g_edx) {
            player_sub(g_eax,g_edx);
            DP_INVOKE(g_esp,0x40d429,FC_ENTRY(fc_guest_splitquad),g_edi);
            return 0;
        }
    }
    packet_vertices();
    return 1;
}

/* A saved indexed draw already owns the span callback in EAX. */
static void packet_indexed(void) {
    DP_AT(0x40d9e9);
    uint32_t callback=g_eax;
    uint32_t surface=g_edx;
    g_eax=MEM32(g_ebp+POLY_BOTTOM_Y);
    g_edx=MEM32(g_ebp+POLY_TOP_Y);
    DP_INVOKE(g_esp,0x40d9f6,FC_ENTRY(fc_guest_polyindexed),g_edi,g_ecx,g_edx,g_eax,g_ebx,surface,callback);
}

/* Both the normal path and a restart have the mode on the stack. */
static void packet_select_mode(void) {
    DP_AT(0x40d988);
    dp_child(0x40d988,FC_ENTRY(fc_guest_rasterselect),g_esp,1);
    DP_INVOKE(g_esp,0x40d996,FC_ENTRY(fc_guest_rasterpolygon),g_ebx,DP_VERTICES);
}

/* Fetch format and blend only after earlier writes to the borrowed
   arguments. The blend byte is read only for materials that use it. */
static void packet_material(void) {
    DP_AT(0x40d7a6);
    g_eax=MEM32(g_ebp+POLY_TOP_Y);
    if ((int32_t)g_eax>0) {
        g_eax*=dp_word(DP_PITCH);
        g_edx+=g_eax;
    }
    uint32_t style=dp_byte(g_edi+FC_DRAW_COMMAND);
    MEM8(g_ebp+POLY_PACKET)=(uint8_t)style;
    uint32_t format=0,blend=0;
    if (fc_dp_textured(style)) {
        format=dp_byte(g_edi+FC_DRAW_FORMAT);
        g_eax=fc_dp_al(g_eax,format);
    }
    FcDpMaterial m=fc_dp_material(style,format);
    if (fc_dp_save_level(m)) MEM8(g_ebp+POLY_COUNT)=m.level;
    else if (m.source!=FC_DP_SOLID) dp_cmp8(format,3);
    if (m.bank_mode==FC_DP_SHADED_BANK) {
        g_ecx=fc_dp_al(g_ecx,style);
        dp_test8(8,style);
    } else if (m.bank_mode) dp_test8(style,8);
    if (m.blend!=FC_DP_NO_BLEND) {
        blend=dp_byte(g_edi+FC_DRAW_BLEND);
        if (m.blend==FC_DP_SAVE_BLEND) {
            MEM8(g_ebp+POLY_TOP_VERTEX)=(uint8_t)blend;
            if (m.source==FC_DP_INDEX8) g_eax=fc_dp_al(g_eax,blend);
        }
    }

    FcDpRoute route=fc_dp_route(m,blend);
    switch (route.draw) {
    case FC_DP_SKIP:
        return;
    case FC_DP_POLY_TINT:
        dp_cmp8(m.level,FC_DP_LIGHT_LEVEL);
        packet_scan(0x40d7f4,FC_ENTRY(fc_guest_polytint));
        return;
    case FC_DP_POLY_SHADE:
        dp_cmp8(m.level,FC_DP_LIGHT_LEVEL);
        packet_scan(0x40d815,FC_ENTRY(fc_guest_polyshade));
        return;
    case FC_DP_POLY_FLAT:
        dp_cmp8(m.level,FC_DP_LIGHT_LEVEL);
        packet_scan(0x40d824,FC_ENTRY(fc_guest_polyflat));
        return;
    case FC_DP_POLY_TEXTURE:
        dp_cmp8(blend,2);
        packet_scan(0x40d8e8,FC_ENTRY(fc_guest_polytexture));
        return;
    case FC_DP_SPAN_NIBBLES:
    case FC_DP_SPAN_BYTE:
    case FC_DP_SPAN_MODULATE:
        g_eax=packet_callback(route.draw);
        packet_indexed();
        return;
    case FC_DP_RASTER_TINT:
        packet_tinted(route.mode);
        return;
    case FC_DP_RASTER_COLOUR:
        g_ecx=fc_dp_al(g_ecx,blend);
        dp_cmp8(blend,2);
        g_eax=route.mode;
        break;
    case FC_DP_RASTER_BANK:
        if (m.blend==FC_DP_DIRECT_BLEND) {
            dp_cmp8(blend,2);
            if (blend!=2) player_add(blend==3?0:0xfffffffeu,m.bank_mode+3);
        }
        g_eax=route.mode;
        break;
    case FC_DP_RASTER_LIGHT:
        g_eax=fc_dp_al(g_eax,m.level);
        dp_cmp8(m.level,FC_DP_LIGHT_LEVEL);
        break;
    case FC_DP_RASTER_LIGHT_ADD:
        dp_cmp8(blend,2);
        break;
    }

    g_esp-=4;
    MEM32(g_esp)=route.mode;
    packet_select_mode();
}

enum PacketStage { POLY_START, POLY_MATERIAL, POLY_SELECT, POLY_INDEXED };

static void packet_poly(enum PacketStage entry) {
    switch (entry) {
    case POLY_START:
        if (packet_prepare()) packet_material();
        break;
    case POLY_MATERIAL: packet_material(); break;
    case POLY_SELECT:  packet_select_mode(); break;
    case POLY_INDEXED: packet_indexed(); break;
    }
    g_edi=MEM32(g_esp);
    g_esi=MEM32(g_esp+4);
    g_ebx=MEM32(g_esp+8);
    g_esp=g_ebp+8;
    g_ebp=MEM32(g_ebp);
}
void fc_guest_packetpoly(void) { packet_poly(POLY_START); }
void fc_guest_resume_packetpoly_0(void) { packet_poly(POLY_MATERIAL); }
void fc_guest_resume_packetpoly_1(void) { packet_poly(POLY_SELECT); }
void fc_guest_resume_packetpoly_2(void) { packet_poly(POLY_INDEXED); }
