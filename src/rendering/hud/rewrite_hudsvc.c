/* HUD record adapters. Keep packing and callback order at the PC boundary. */
#include "native_hudsvc.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "math/native_vector.h"
#include "rewrite_hudsvc_frame.h"

static inline void hud_end_trio(uint32_t f) {
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_esp=f+16;
}

void fc_guest_addpalette(void) {
    uint32_t sp=g_esp;
    g_eax=hudsvc_word(0x4a28bc);
    player_sub(g_eax,FC_HUD_PALETTE_LIMIT);
    if ((int32_t)g_eax<FC_HUD_PALETTE_LIMIT) {
        uint32_t blue=MEM32(sp+12);
        g_edx=MEM32(sp+8);
        g_ecx=MEM32(sp+4);
        HUDSVC_INVOKE(sp,0x435daa,FC_ENTRY(fc_guest_buildpalette),g_eax,g_ecx,g_edx,blue);
        g_eax=hudsvc_word(0x4a28bc);
        player_flags(FK_INC,g_eax,1,g_flag_cf);
        hudsvc_store(0x4a28bc,++g_eax);
    }
    g_esp=sp+4;
}

void fc_guest_buildpalette(void) {
    uint32_t sp=g_esp;
    MEM32(sp-28)=g_ebx;
    uint32_t index=MEM32(sp+4);
    if ((int32_t)index>=0 && (int32_t)index<=(int32_t)hudsvc_word(0x4a28bc)) {
        int wide=hudsvc_byte(0x511ee0)!=0;
        MEM32(sp-32)=g_edi;
        MEM32(sp-36)=g_esi;
        MEM32(sp-40)=g_ebp;
        MEM32(sp-24)=wide?5:15;
        MEM32(sp-20)=wide?11:10;
        MEM32(sp-16)=wide?6:5;
        unsigned r=MEM8(sp+8),g=MEM8(sp+12),b=MEM8(sp+16);
        MEM32(sp-4)=b;
        MEM32(sp-8)=g;
        MEM32(sp-12)=r;
        uint16_t palette[FC_HUD_PALETTE_SIZE];
        fc_hud_palette(palette,r,g,b,wide);
        for (unsigned i=0;i<FC_HUD_PALETTE_SIZE;i++)
            hudsvc_store16(0x4a1d50+index*32+2*i,palette[i]);
        /* The caller can see the final interpolation accumulators. */
        MEM32(sp+4)=17*g;
        MEM32(sp+8)=r<<(wide?11:10);
        MEM32(sp+12)=0;
        MEM32(sp+16)=17*b;
        g_eax=g;
        g_ecx=b;
        g_edx=17*b;
    }
    player_add(sp-24,24);
    g_esp=sp+4;
}

void fc_guest_glyphrecord(void) {
    g_ecx=MEM32(g_esp+4);
    uint32_t code=MEM32(g_esp+8);
    uint32_t index=hudsvc_byte(g_ecx+28+code);
    g_edx=hudsvc_word(g_ecx+16);
    player_add(11*index,g_edx);
    g_eax=g_edx+11*index;
    g_esp+=4;
}

void fc_guest_glyphdraw(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=hudsvc_word(FC_DRAW_CURSOR);
    hudsvc_store(FC_DRAW_CURSOR,g_esi+FC_DRAW_PACKET_BYTES);
    uint32_t code=MEM32(sp+4);
    hudsvc_store(g_esi,0);
    g_ecx=hudsvc_word(0x4a28b8);
    fc_frame_test32(code,255);
    g_eax=code&255;
    HUDSVC_INVOKE(sp-4,0x436157,FC_ENTRY(fc_guest_glyphrecord),g_ecx,g_eax);
    uint32_t record=g_eax,packet=g_esi;
    hudsvc_store8(packet+FC_DRAW_COMMAND,0x8e);
    hudsvc_store8(packet+FC_DRAW_BLEND,1);
    hudsvc_store16(packet+FC_DRAW_XY,MEM32(sp+8)+hudsvc_i8(record+9));
    hudsvc_store16(fc_draw_y(packet,0),MEM32(sp+12)+hudsvc_i8(record+10));
    static const unsigned crop[4]={4,6,2,3};
    for (unsigned i=0;i<4;i++) hudsvc_store8(packet+FC_DRAW_UV+i,hudsvc_byte(record+crop[i]));
    hudsvc_store8(packet+FC_DRAW_FORMAT,hudsvc_byte(hudsvc_word(0x4a28b8))-1);
    uint32_t image=hudsvc_word(hudsvc_word(0x4a28b8)+20);
    hudsvc_store8(packet+FC_DRAW_SLOT,13);
    hudsvc_store(packet+FC_DRAW_PIXELS,image+16);
    uint32_t ink=MEM16(sp+16);
    player_add(32*ink,0x4a1d50);
    g_edx=0x4a1d50+32*ink;
    hudsvc_store(packet+FC_DRAW_PALETTE,g_edx);
    g_ecx=hudsvc_half(0x48b2b0+ink*2);
    hudsvc_store16(packet+FC_DRAW_COLOUR+2,g_ecx);
    g_esi=MEM32(sp-4);
    g_eax=hudsvc_i8(record+8);
    g_esp=sp+4;
}

/* A continuation has the original signed total in ESI. Preserve the final
   division correction and flags for callers that inspect the guest frame. */
static void hud_finish_width(unsigned mode) {
    uint32_t n=g_esi,value=fc_hud_width(n,mode),bias;
    switch (mode) {
    case 0:player_shift(value,n>>31);break;
    case 1:case 8:case 10:
        bias=(n*(mode==1?16u:mode==8?4u:2u))>>31;
        if (mode==8) g_ecx=4*n;
        if (mode==10) g_ecx=bias;
        g_edx=value;
        player_add(value-bias,bias);
        break;
    case 2:case 3:case 5:case 6:
        if (mode==2) g_ecx=n>>31;
        if (mode==6) g_ecx=(int32_t)n>0;
        g_edx=mode==3?(n>>31)*3:value-n;
        player_add(n,value-n);
        break;
    case 7:
        g_edx=((n*5)>>31)*7;
        player_shift(value,((n*5+g_edx)>>2)&1);
        break;
    case 9:player_shift(value,n&1);break;
    }
    g_eax=value;
    hud_end_trio(g_esp);
}

void fc_guest_textwidth(void) {
    uint32_t sp=g_esp;
    fc_frame_save_ebx_esi_edi(sp);
    g_esp=sp-12;
    g_ebx=hudsvc_word(0x4a28b8);
    g_esi=0;
    if (g_ebx) {
        g_edi=MEM32(sp+4);
        for (;;) {
            uint32_t code=hudsvc_byte(g_edi++);
            if (!code) break;
            if ((int8_t)code<32) continue;
            g_eax=code;
            fc_frame_cmp8(code,32);
            HUDSVC_INVOKE(sp-12,0x4362a3,FC_ENTRY(fc_guest_glyphrecord),g_ebx,code);
            g_ecx=hudsvc_i8(g_eax+8);
            g_esi+=g_ecx;
        }
    }
    g_eax=hudsvc_word(0x511e58);
    player_sub(g_eax,10);
    if (g_eax<=10) FC_SWITCH(0x4363a4+4*g_eax);
    hud_finish_width(g_eax);
}
void fc_guest_resume_textwidth_0(void) { hud_finish_width(0); }
void fc_guest_resume_textwidth_1(void) { hud_finish_width(1); }
void fc_guest_resume_textwidth_2(void) { hud_finish_width(2); }
void fc_guest_resume_textwidth_3(void) { hud_finish_width(3); }
void fc_guest_resume_textwidth_4(void) { hud_finish_width(5); }
void fc_guest_resume_textwidth_5(void) { hud_finish_width(6); }
void fc_guest_resume_textwidth_6(void) { hud_finish_width(7); }
void fc_guest_resume_textwidth_7(void) { hud_finish_width(8); }
void fc_guest_resume_textwidth_8(void) { hud_finish_width(9); }
void fc_guest_resume_textwidth_9(void) { hud_finish_width(10); }
void fc_guest_resume_textwidth_10(void) { hud_finish_width(4); }

enum hud_text_phase { HUD_FIRST, HUD_CODE, HUD_NEXT };

static void hud_text(enum hud_text_phase phase) {
    uint32_t f=g_esp;
    if (phase==HUD_FIRST) {
        g_ebp=MEM32(f+20);
        g_eax=fc_frame_low8(g_eax,hudsvc_byte(g_ebp));
        if (!(g_eax&255)) goto end;
        g_ebx=MEM32(f+32);
    }
    if (phase==HUD_NEXT) goto next;
    do {
        unsigned code=g_eax&255;
        g_ebp++;
        MEM8(f+28)=code;
        if (code>=10 && code<32) {
            g_ebx=fc_frame_low16(g_ebx,code-10);
        } else {
            /* The caller can still see the old high bytes of the Y slot. */
            fc_frame_cmp8(code,code<10?10:32);
            g_eax=MEM32(f+28);
            HUDSVC_INVOKE(f,0x4360e3,FC_ENTRY(fc_guest_glyphdraw),g_eax,g_esi,g_edi,g_ebx);
            g_esi+=g_eax;
        }
next:
        g_eax=fc_frame_low8(g_eax,hudsvc_byte(g_ebp));
    } while (g_eax&255);
end:
    fc_frame_test8(g_eax,g_eax);
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_ebx=MEM32(f+12);
    g_esp=f+20;
}

static void hud_origin(unsigned mode) {
    uint32_t x=MEM32(g_esp+24),y=MEM32(g_esp+28);
    g_esi=fc_hud_origin(x,mode,0);
    g_edi=fc_hud_origin(y,mode,1);
    /* Preserve temporary values at the first glyph boundary, including
       empty strings and strings consisting entirely of ink changes. */
    uint32_t hx=(int32_t)x>>1,hy=(int32_t)y>>1;
    switch (mode) {
    case 1:g_eax=y;g_ecx=hx;g_edx=hy;break;
    case 2:g_ecx=hy;g_edx=hx;break;
    case 3:g_ecx=x*8;g_edx=g_esi;g_eax=g_esi>>31;break;
    case 5:case 8:g_eax=x;g_ecx=hy;g_edx=hx;break;
    case 6:g_eax=y+2;break;
    case 7:g_ecx=y*16;g_eax=g_ecx>>31;g_edx=g_edi-6-g_eax;break;
    case 9:g_eax=y;break;
    case 10:g_eax=y;g_ecx=x&~1u;g_edx=y&~1u;break;
    }
    hud_text(HUD_FIRST);
}

void fc_guest_textdraw(void) {
    uint32_t sp=g_esp;
    g_eax=hudsvc_word(0x4a28b8);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    g_esp=sp-16;
    if (!g_eax) {
        player_test(0);
        g_esp=sp+4;
        return;
    }
    g_eax=hudsvc_word(0x511e58)-1;
    if (g_eax<=9) FC_SWITCH(0x4360fc+4*g_eax);
    hud_origin(g_eax+1);
}
void fc_guest_resume_textdraw_0(void) { hud_origin(2); }
void fc_guest_resume_textdraw_1(void) { hud_origin(1); }
void fc_guest_resume_textdraw_2(void) { hud_origin(3); }
void fc_guest_resume_textdraw_3(void) { hud_origin(4); }
void fc_guest_resume_textdraw_4(void) { hud_origin(5); }
void fc_guest_resume_textdraw_5(void) { hud_origin(6); }
void fc_guest_resume_textdraw_6(void) { hud_origin(7); }
void fc_guest_resume_textdraw_7(void) { hud_origin(8); }
void fc_guest_resume_textdraw_8(void) { hud_origin(9); }
void fc_guest_resume_textdraw_9(void) { hud_origin(10); }
void fc_guest_resume_textdraw_10(void) { hud_text(HUD_FIRST); }
void fc_guest_resume_textdraw_11(void) { hud_text(HUD_CODE); }
void fc_guest_resume_textdraw_12(void) { hud_text(HUD_NEXT); }

static inline uint32_t hud_alloc_packet(void) {
    uint32_t packet=hudsvc_word(FC_DRAW_CURSOR);
    hudsvc_store(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    return packet;
}

void fc_guest_meterpanel(void) {
    uint32_t sp=g_esp,packet=hud_alloc_packet(),color=MEM32(sp+4);
    hudsvc_store(packet,0);
    hudsvc_store8(packet+FC_DRAW_BLEND,1);
    hudsvc_store8(packet+FC_DRAW_COMMAND,MEM8(sp+24)?0x3d:0x35);
    hudsvc_store8(packet+FC_DRAW_COLOUR+1,(color>>8)&124);
    hudsvc_store8(packet+FC_DRAW_COLOUR+2,(color>>3)&124);
    hudsvc_store8(packet+FC_DRAW_COLOUR+3,(color&31)*4);
    for (unsigned i=0;i<4;i++) hudsvc_store16(packet+FC_DRAW_XY+2*i,MEM16(sp+8+4*i));
    g_eax=packet;
    g_ecx=fc_frame_low16(color,MEM16(sp+16));
    g_edx=fc_frame_low16(color>>3,MEM16(sp+20));
    player_shift((color&31)<<26,0);
    g_esp=sp+4;
}

void fc_guest_metericon(void) {
    uint32_t sp=g_esp;
    fc_frame_save_ebx_esi_edi(sp);
    uint32_t u=MEM32(sp+4)*34+35;
    uint32_t packet=hud_alloc_packet();
    hudsvc_store(packet,0);
    uint32_t sheet=hudsvc_word(0x50dc48);
    hudsvc_store8(packet+FC_DRAW_COMMAND,0xbc);
    hudsvc_store8(packet+FC_DRAW_BLEND,1);
    int blink=MEM32(sp+8) && (hudsvc_byte(0x511ee4)&0x40);
    hudsvc_store8(packet+FC_DRAW_COLOUR+1,blink?0xc0:0x60);
    hudsvc_store8(packet+FC_DRAW_COLOUR+2,blink?0xa0:0x60);
    hudsvc_store8(packet+FC_DRAW_COLOUR+3,blink?0xa0:0x60);
    uint32_t x=MEM32(sp+12)*8,y=MEM32(sp+16)*8;
    hudsvc_store16(packet+FC_DRAW_XY,x);
    hudsvc_store16(fc_draw_y(packet,0),y-128);
    hudsvc_store16(fc_draw_y(packet,1),y-128);
    hudsvc_store16(fc_draw_x(packet,1),x+128);
    hudsvc_store16(fc_draw_x(packet,2),x+128);
    hudsvc_store16(fc_draw_y(packet,2),y);
    hudsvc_store16(fc_draw_x(packet,3),x);
    hudsvc_store16(fc_draw_y(packet,3),y);
    hudsvc_store(packet+FC_DRAW_PALETTE,hudsvc_word(sheet+48)+0x4000);
    g_edx=(hudsvc_word(sheet+36)>>16)&0xff0f;
    hudsvc_store8(packet+FC_DRAW_FORMAT,g_edx);
    g_ecx=hudsvc_word(sheet+40);
    hudsvc_store(packet+FC_DRAW_PIXELS,g_ecx);
    hudsvc_store8(packet+FC_DRAW_UV,u);
    hudsvc_store8(fc_draw_uv(packet,1),u+32);
    hudsvc_store8(fc_draw_uv(packet,2),u+32);
    hudsvc_store8(fc_draw_uv(packet,3),u);
    hudsvc_store8(packet+FC_DRAW_SLOT,10);
    hudsvc_store8(fc_draw_uv(packet,0)+1,1);
    hudsvc_store8(fc_draw_uv(packet,1)+1,1);
    hudsvc_store8(fc_draw_uv(packet,2)+1,33);
    hudsvc_store8(fc_draw_uv(packet,3)+1,33);
    g_eax=packet;
    g_ecx=fc_frame_low8(g_ecx,33);
    player_flags(FK_NARROW(FK_ADD,24),u<<24,32u<<24,(u&255)>=224);
    hud_end_trio(sp-12);
}

static void hud_meter_gradient(uint32_t x,uint32_t top,uint32_t base,
                               FcHudChannel r,FcHudChannel g,FcHudChannel b) {
    /* Adjacent quads share the bright central edge. Preserve the order
       of the PC stores, including first and last vertex colors. */
    uint32_t left=hud_alloc_packet();
    hudsvc_store16(left+40,x);
    hudsvc_store16(left+52,x);
    hudsvc_store8(left+26,g.shade);
    hudsvc_store8(left+27,b.shade);
    hudsvc_store8(left+29,r.bright);
    hudsvc_store8(left+30,g.bright);
    hudsvc_store8(left+31,b.bright);
    hudsvc_store8(left+33,r.bright);
    hudsvc_store8(left+34,g.bright);
    hudsvc_store8(left+35,b.bright);
    hudsvc_store8(left+38,g.shade);
    hudsvc_store16(left+44,x+32);
    hudsvc_store16(left+48,x+32);
    hudsvc_store(left,0);
    hudsvc_store8(left+4,0x5c);
    hudsvc_store8(left+6,1);
    hudsvc_store16(left+42,top);
    hudsvc_store16(left+46,top);
    hudsvc_store16(left+50,base);
    hudsvc_store16(left+54,base);
    hudsvc_store8(left+25,r.shade);
    hudsvc_store8(left+37,r.shade);
    hudsvc_store8(left+39,b.shade);

    uint32_t right=hud_alloc_packet();
    hudsvc_store16(right+40,x+32);
    hudsvc_store16(right+42,top);
    hudsvc_store16(right+44,x+64);
    hudsvc_store16(right+48,x+64);
    hudsvc_store16(right+46,top);
    hudsvc_store8(right+26,g.bright);
    hudsvc_store16(right+52,x+32);
    hudsvc_store8(right+27,b.bright);
    hudsvc_store8(right+29,r.shade);
    hudsvc_store8(right+30,g.shade);
    hudsvc_store8(right+33,r.shade);
    hudsvc_store8(right+25,r.bright);
    hudsvc_store8(right+37,r.bright);
    hudsvc_store(right,0);
    hudsvc_store8(right+4,0x5c);
    hudsvc_store8(right+6,1);
    hudsvc_store16(right+50,base);
    hudsvc_store16(right+54,base);
    hudsvc_store8(right+31,b.shade);
    hudsvc_store8(right+34,g.shade);
    hudsvc_store8(right+35,b.shade);
    hudsvc_store8(right+38,g.bright);
    hudsvc_store8(right+39,b.bright);
}

void fc_guest_meterbar(void) {
    uint32_t sp=g_esp,f=sp-16;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    uint32_t x=g_esi=MEM32(sp+4),y=g_edi=MEM32(sp+8);
    g_eax=x*2;
    HUDSVC_INVOKE(f,0x435570,FC_ENTRY(fc_guest_meterpanel),0x2000,2*x,2*y-96,16,96,1);

    int dim=MEM32(sp+28) && (hudsvc_word(0x511ee4)&128);
    FcHudChannel r=fc_hud_channel(MEM32(sp+16),dim);
    FcHudChannel g=fc_hud_channel(MEM32(sp+20),dim);
    FcHudChannel b=fc_hud_channel(MEM32(sp+24),dim);
    uint32_t top=8*y-4*MEM32(sp+12);
    MEM32(sp+4)=b.shade;
    MEM32(sp+8)=g.shade;
    MEM32(sp+16)=r.bright;
    MEM32(sp+20)=g.bright;
    MEM32(sp+24)=b.bright;
    MEM32(sp+28)=8*x+32;
    hud_meter_gradient(8*x,top,8*y,r,g,b);

    g_ebp=8*y;
    g_esi=x+2;
    g_ebx=2*g_esi;
    g_ecx=fc_frame_low8(fc_frame_low16(top,8*x+32),g.bright);
    g_edx=fc_frame_low8(8*x+64,b.bright);
    g_eax=2*y-96;
    player_sub(x+4,2);
    HUDSVC_INVOKE(f,0x43576c,FC_ENTRY(fc_guest_meterpanel),0x7fff,g_ebx,g_eax,8,2,0);
    g_eax=2*y-48;
    HUDSVC_INVOKE(f,0x435785,FC_ENTRY(fc_guest_meterpanel),0x7fff,g_ebx,g_eax,8,2,0);
    g_ecx=2*y-2;
    HUDSVC_INVOKE(f,0x43579e,FC_ENTRY(fc_guest_meterpanel),0x7fff,g_ebx,g_ecx,8,2,0);
    g_edx=2*y-72;
    g_esi=g_ebx+2;
    HUDSVC_INVOKE(f,0x4357bb,FC_ENTRY(fc_guest_meterpanel),0x7fff,g_esi,g_edx,4,2,0);
    g_eax=2*y-24;
    HUDSVC_INVOKE(f,0x4357d4,FC_ENTRY(fc_guest_meterpanel),0x7fff,g_esi,g_eax,4,2,0);
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_ebx=MEM32(f+12);
    g_esp=sp+4;
}

static inline uint32_t hud_direction_packet(uint32_t kind,uint32_t color) {
    uint32_t p=hud_alloc_packet();
    hudsvc_store(p,0);
    hudsvc_store8(p+4,kind);
    hudsvc_store(p+24,color);
    return p;
}

static inline uint32_t hud_coord(uint32_t v) { return (uint32_t)((int32_t)v>>13); }

void fc_guest_hudheading(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    g_edx=MEM32(sp+8);
    g_eax=sp+8;
    g_ecx=sp-4;
    HUDSVC_INVOKE(sp-4,0x44a410,FC_ENTRY(fc_guest_sincos),g_edx,g_ecx,g_eax);
    uint32_t x=MEM32(sp+4),sin=MEM32(sp-4),cos=MEM32(sp+8);
    uint32_t p=hud_direction_packet(0x32,MEM32(sp+12));
    uint32_t end=0x1e0000+30*sin;
    hudsvc_store16(p+40,hud_coord(x+24*cos));
    hudsvc_store16(p+42,hud_coord(0x1e0000+24*sin));
    hudsvc_store16(p+44,hud_coord(x+30*cos));
    g_edx=hud_coord(end);
    hudsvc_store16(p+46,g_edx);
    player_shift(g_edx,(end>>12)&1);
    g_eax=p;
    g_ecx=sin;
    g_esp=sp+4;
}

void fc_guest_allyheading(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    fc_frame_save_ebx_esi_edi(sp-4);
    g_edx=MEM32(sp+8);
    g_eax=sp-4;
    g_ecx=sp+8;
    HUDSVC_INVOKE(sp-16,0x44a4b3,FC_ENTRY(fc_guest_sincos),g_edx,g_ecx,g_eax);
    uint32_t center=MEM32(sp+4),sin=MEM32(sp+8),cos=MEM32(sp-4);
    uint32_t p=hud_direction_packet(0x33,MEM32(sp+12));
    for (unsigned i=0;i<3;i++) {
        uint32_t vertex=0x48c5d0+4*i;
        uint32_t x=cos*hudsvc_i16(vertex);
        x-=sin*hudsvc_i16(vertex+2);
        hudsvc_store16(p+40+4*i,hud_coord(center+x));
        uint32_t y=sin*hudsvc_i16(vertex);
        y+=cos*hudsvc_i16(vertex+2);
        hudsvc_store16(p+42+4*i,hud_coord(0x1e0000+y));
    }
    player_sub(0x48c5de,0x48c5de);
    g_eax=0x48c5de;
    g_ecx=cos;
    g_edx=center;
    hud_end_trio(sp-16);
    g_esp=sp+4;
}

void fc_guest_bearing(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_esi=MEM32(sp+4);
    uint32_t dz=MEM32(sp+8)-hudsvc_word(g_esi+88);
    uint32_t dx=MEM32(sp+12)-hudsvc_word(g_esi+80);
    g_eax=dz;
    g_ecx=dx;
    if (!fc_hud_show_bearing(dz,dx)) {
        g_edx=(uint32_t)((int32_t)dx>>31);
        g_eax&=~255u;
        fc_frame_test8(0,0);
    } else {
        /* Either comparison may feed the heading helper. */
        uint32_t delta=dz;
        uint32_t mag=delta>>31?0-delta:delta;
        if ((int32_t)mag<=8192) delta=dx;
        g_edx=(uint32_t)((int32_t)delta>>31);
        g_edi=(delta+g_edx)^g_edx;
        player_sub(g_edi,8192);
        HUDSVC_INVOKE(sp-8,0x44a583,FC_ENTRY(fc_guest_heading),dz,dx);
        g_ecx=hudsvc_i16(g_esi+176);
        g_edx=MEM32(sp+16);
        uint32_t phase=(uint32_t)((int32_t)g_eax>>12)-g_ecx;
        player_sub(phase,1024);
        g_eax=phase-1024;
        hudsvc_store(g_edx,g_eax);
        g_eax=fc_frame_low8(g_eax,1);
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_compass(void) {
    uint32_t sp=g_esp,f=sp-24,actor=MEM32(sp+4);
    MEM32(f+12)=g_ebx;
    MEM32(f+8)=g_ebp;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    g_esi=actor;
    g_eax=hudsvc_word(actor+172);
    unsigned slot=hudsvc_byte(g_eax+193);
    g_edi=fc_hud_radar_center(slot,slot==1 && hudsvc_byte(0x511f54));
    MEM32(sp-4)=g_edi;
    g_ecx=hudsvc_i16(actor+176);
    player_sub(0xfffff800,g_ecx);
    g_eax=0xfffff800-g_ecx;
    MEM32(sp-8)=g_eax;
    HUDSVC_INVOKE(f,0x44a303,FC_ENTRY(fc_guest_hudheading),g_edi,g_eax,0xf8f8f800);

    /* A second line points to the other player in co-op. */
    g_eax=hudsvc_word(0x511f50);
    if ((int32_t)g_eax>1) {
        g_edx=hudsvc_word(0x511f80);
        g_eax=hudsvc_word(g_edx+92);
        if (!g_eax) {
            uint32_t index=hudsvc_i8(hudsvc_word(actor+172)+193);
            player_sub(0x511fd4,index*4);
            uint32_t other=hudsvc_word(0x511fd4-index*4);
            g_ecx=sp-8;
            g_edx=hudsvc_word(other+80);
            g_eax=hudsvc_word(other+88);
            HUDSVC_INVOKE(f,0x44a349,FC_ENTRY(fc_guest_bearing),actor,g_eax,g_edx,g_ecx);
            if (g_eax&255) {
                fc_frame_test8(g_eax,g_eax);
                g_ecx=MEM32(sp-8);
                HUDSVC_INVOKE(f,0x44a360,FC_ENTRY(fc_guest_hudheading),g_edi,g_ecx,0xf80000);
            }
        }
    }

    /* Eight tracked indicators. Only the first bit of each three-bit
       field participates, and the clock gates the entire set. */
    if (hudsvc_word(0x511ee4)&0x180) {
        g_edx=hudsvc_word(actor+172);
        g_ebp=hudsvc_word(g_edx+768);
        if (g_ebp && ((g_ebx=hudsvc_word(g_ebp+164))&0x249249)) {
            g_edi=g_ebp+176;
            for (g_esi=0;g_esi<8;g_esi++,g_edi+=4,g_ebx>>=3) {
                if (!(g_ebx&1)) continue;
                g_ecx=hudsvc_i16(g_edi+2)<<9;
                g_edx=hudsvc_i16(g_edi);
                player_shift(g_edx<<9,(g_edx>>23)&1);
                g_edx<<=9;
                g_eax=actor;
                HUDSVC_INVOKE(f,0x44a3bc,FC_ENTRY(fc_guest_bearing),actor,g_edx,g_ecx,sp-8);
                if (!(g_eax&255)) continue;
                g_ecx=fc_frame_low8(g_ecx,hudsvc_byte(g_ebp+168+g_esi));
                fc_frame_test32(g_ecx,31);
                g_eax=MEM32(sp-8);
                g_edx=hudsvc_word(0x50e380+(g_ecx&31)*4);
                g_ecx=MEM32(sp-4);
                HUDSVC_INVOKE(f,0x44a3e4,FC_ENTRY(fc_guest_allyheading),g_ecx,g_eax,g_edx);
            }
        }
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_ebx=MEM32(f+12);
    player_add(sp-8,8);
    g_esp=sp+4;
}

static void hud_mark_dot(uint32_t p,uint32_t x,uint32_t y) {
    hudsvc_store(p,0);
    hudsvc_store8(p+4,0xbd);
    hudsvc_store8(p+6,1);
    hudsvc_store16(p+40,x+53);
    hudsvc_store16(p+42,y+58);
    hudsvc_store(p+16,hudsvc_word(hudsvc_word(0x50dc44)+48)+0x4000);
    uint32_t page=hudsvc_word(hudsvc_word(0x50dc44)+36)>>16;
    fc_frame_test8(page,15);
    hudsvc_store8(p+5,page&15);
    g_edx=hudsvc_word(0x50dc44);
    uint32_t image=hudsvc_word(g_edx+40);
    hudsvc_store8(p+7,9);
    hudsvc_store(p+20,image);
    g_ecx=fc_frame_low8(image,3);
    hudsvc_store8(p+8,128);
    hudsvc_store8(p+9,201);
    hudsvc_store8(p+10,3);
    hudsvc_store8(p+11,3);
}

static void hud_mark_shape(uint32_t p,uint32_t x,uint32_t y,uint32_t shape) {
    uint32_t last;
    if (shape==1) {
        hudsvc_store(p,0);
        hudsvc_store8(p+4,3);
        hudsvc_store16(p+40,4*(x+56));
        hudsvc_store16(p+42,4*(y+56));
        hudsvc_store16(p+44,4*(x+64));
        hudsvc_store16(p+46,4*(y+64));
        hudsvc_store16(p+48,4*(x+48));
        hudsvc_store16(p+50,4*(y+64));
        last=x+48;
    } else {
        hudsvc_store16(p+42,4*(y+54));
        hudsvc_store16(p+40,4*(x+56));
        hudsvc_store16(p+44,4*(x+62));
        hudsvc_store16(p+48,4*(x+56));
        hudsvc_store(p,0);
        hudsvc_store8(p+4,4);
        hudsvc_store16(p+46,4*(y+60));
        g_edx=4*(y+66);
        hudsvc_store16(p+50,g_edx);
        hudsvc_store16(p+52,4*(x+50));
        hudsvc_store16(p+54,4*(y+60));
        last=x+50;
    }
    player_shift(4*last,(last>>30)&1);
    g_ecx=4*last;
}

void fc_guest_worldmark(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_ecx;
    fc_frame_save_ebx_esi_edi(sp-8);
    uint32_t position=MEM32(sp+4);
    uint32_t z=hudsvc_word(0x4a2c38);
    uint32_t dz=hudsvc_word(position+8)-z;
    MEM32(sp+4)=dz;
    g_edx=(uint32_t)((int32_t)dz>>31);
    g_ecx=(dz+g_edx)^g_edx;
    if ((int32_t)g_ecx>FC_HUD_MARK_LIMIT) goto outside;
    uint32_t dx=hudsvc_word(position);
    dx-=hudsvc_word(0x4a2c3c);
    MEM32(sp-8)=dx;
    g_edx=(uint32_t)((int32_t)dx>>31);
    if ((int32_t)((dx+g_edx)^g_edx)>FC_HUD_MARK_LIMIT) goto outside;
    FcApproximation distance=fc_distance2(dx,dz);
    g_ecx=distance.major;
    g_edx=distance.minor;
    if ((int32_t)(distance.major+distance.correction)>FC_HUD_MARK_LIMIT) goto outside;

    /* The projection matrix is reread for the second output. Round
       both products individually before the 1.5x screen conversion. */
    uint32_t y=fc_fixed_product(dz,hudsvc_word(0x4a2c44));
    y+=fc_fixed_product(dx,hudsvc_word(0x4a2c40));
    uint32_t x=fc_fixed_product(dz,hudsvc_word(0x4a2c40));
    x-=fc_fixed_product(dx,hudsvc_word(0x4a2c44));
    g_edx=MEM32(sp+12);
    x=fc_hud_plot_axis(x)+2*g_edx;
    y=fc_hud_plot_axis(y);
    uint32_t shape=MEM32(sp+16),packet=hud_alloc_packet();
    hudsvc_store(packet+FC_DRAW_COLOUR,MEM32(sp+8));
    if (shape) hud_mark_shape(packet,x,y,shape);
    else hud_mark_dot(packet,x,y);
    g_eax=1;
    goto done;
outside:
    hud_zero();
done:
    hud_end_trio(sp-20);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_mapmarks(void) {
    uint32_t sp=g_esp,f=sp-32;
    MEM32(f+12)=g_ebx;
    MEM32(f+8)=g_ebp;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    g_ebx=MEM32(sp+4);
    player_sub(sp,16);
    HUDSVC_INVOKE(f,0x43bfbc,FC_ENTRY(fc_guest_compass),g_ebx);
    uint32_t data=hudsvc_word(g_ebx+172);
    int second=hudsvc_byte(data+193)==1 && hudsvc_byte(0x511f54);
    uint32_t offset=second?102:2;
    MEM32(sp+4)=offset;
    uint32_t blink=hudsvc_word(0x511ee4)&128;
    MEM32(sp-16)=blink;

    /* Take the registry length once. Read each actor at its turn. */
    g_esi=0x50e428;
    g_eax=hudsvc_word(0x50e420);
    if ((int32_t)g_eax>0) {
        for (g_edi=g_eax;g_edi;g_edi--) {
            g_edx=hudsvc_word(g_esi);
            g_esi+=4;
            g_eax=hudsvc_word(g_edx+8);
            if ((int32_t)g_eax<=0) continue;
            g_eax=hudsvc_byte(g_edx+35);
            if (!g_eax || (hudsvc_byte(g_edx+36)&0x30)) continue;
            g_ecx=g_eax&31;
            if (g_ecx>=23) g_ebp=blink;
            if (!fc_hud_mark_visible(g_ecx,blink)) continue;
            g_ecx=hudsvc_word(0x50e380+g_ecx*4);
            g_edx+=80;
            unsigned shape=g_eax>>5;
            player_shift(shape,(g_eax>>4)&1);
            g_eax=offset;
            HUDSVC_INVOKE(f,0x43c04c,FC_ENTRY(fc_guest_worldmark),g_edx,g_ecx,offset,shape);
        }
    }

    /* Authored markers use the third bit of each three-bit field. */
    g_edx=hudsvc_word(g_ebx+172);
    g_ebp=hudsvc_word(g_edx+768);
    if (g_ebp && ((g_ebx=hudsvc_word(g_ebp+164))&0x924924)) {
        g_esi=g_ebp+176;
        for (g_edi=0;g_edi<8;g_edi++,g_esi+=4,g_ebx>>=3) {
            MEM32(sp-8)=0;
            if (!(g_ebx&4)) continue;
            uint32_t x=hudsvc_i16(g_esi+2);
            g_edx=hudsvc_i16(g_esi)<<9;
            g_ecx=hudsvc_byte(g_ebp+168+g_edi);
            MEM32(sp-12)=x<<9;
            MEM32(sp-4)=g_edx;
            g_eax=g_ecx&31;
            if (g_eax>=23) g_edx=blink;
            if (!fc_hud_mark_visible(g_eax,blink)) continue;
            g_edx=hudsvc_word(0x50e380+g_eax*4);
            g_eax=sp-12;
            unsigned shape=g_ecx>>5;
            player_shift(shape,(g_ecx>>4)&1);
            g_ecx=offset;
            HUDSVC_INVOKE(f,0x43c0d0,FC_ENTRY(fc_guest_worldmark),g_eax,g_edx,offset,shape);
        }
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_ebx=MEM32(f+12);
    player_add(sp-16,16);
    g_esp=sp+4;
}

enum { HUD_TARGET_SHEET=8, HUD_VIEW_BASIS=40, HUD_VIEW_EYE=124 };

static void hud_target_sprite(uint32_t target) {
    uint32_t p=hud_alloc_packet();
    hudsvc_store(p,0);
    hudsvc_store8(p+FC_DRAW_COMMAND,0x8d);
    hudsvc_store8(p+FC_DRAW_BLEND,1);
    hudsvc_store8(p+FC_DRAW_UV,0);
    hudsvc_store8(p+FC_DRAW_UV+1,0xd2);
    hudsvc_store8(p+FC_DRAW_UV+3,FC_HUD_TARGET_SIZE);
    hudsvc_store8(p+FC_DRAW_UV+2,FC_HUD_TARGET_SIZE);
    hudsvc_store16(fc_draw_x(p,0),fc_hud_target_corner((int16_t)MEM16(target+PC_POINT_X)));
    hudsvc_store8(p+FC_DRAW_FORMAT,7);
    hudsvc_store16(fc_draw_y(p,0),fc_hud_target_corner((int16_t)MEM16(target+PC_POINT_Y)));
    uint32_t sheet=fc_draw_sheet_slot(HUD_TARGET_SHEET);
    uint32_t palette=hudsvc_word(hudsvc_word(sheet)+48);
    hudsvc_store(p+FC_DRAW_PALETTE,palette+0x4000);
    g_edx=hudsvc_word(hudsvc_word(sheet)+40);
    hudsvc_store8(p+FC_DRAW_SLOT,HUD_TARGET_SHEET);
    hudsvc_store(p+FC_DRAW_PIXELS,g_edx);
    player_add(palette,0x4000);
}

static void hud_sight_line(uint32_t points) {
    int16_t muzzle=(int16_t)MEM16(points+PC_POINT_Z);
    int16_t impact=(int16_t)MEM16(points+PC_POINT_BYTES+PC_POINT_Z);
    FcSightDepth depth=fc_hud_sight_depth(muzzle,impact);
    uint32_t p=hud_alloc_packet();
    hudsvc_store8(p+FC_DRAW_COMMAND,0x3a);
    hudsvc_store8(p+FC_DRAW_BLEND,2);
    g_eax=p;
    g_ecx=depth.key;
    hudsvc_store(p,g_ecx);
    g_edx=depth.relative;
    for (unsigned i=0;i<2;i++) {
        uint32_t point=points+PC_POINT_BYTES*i;
        g_edx=fc_frame_low16(g_edx,MEM16(point+PC_POINT_X));
        hudsvc_store16(fc_draw_x(p,i),g_edx);
        g_ecx=fc_frame_low16(g_ecx,MEM16(point+PC_POINT_Y));
        hudsvc_store16(fc_draw_y(p,i),g_ecx);
    }
    hudsvc_store8(p+FC_DRAW_COLOUR+1,32);
    hudsvc_store8(p+FC_DRAW_COLOUR+2,0);
    hudsvc_store8(p+FC_DRAW_COLOUR+3,0);
    hudsvc_store8(p+FC_DRAW_COLOUR,0);
}

void fc_guest_reticle(void) {
    uint32_t sp=g_esp,f=sp-76;
    uint32_t points=sp-60,source=sp-36,hit=sp-24,target=sp-12;
    MEM32(f+12)=g_ebx;
    MEM32(f+8)=g_ebp;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    g_ecx=MEM32(sp+4);
    g_ebx=0;
    /* Retention checks the occupant earlier. The HUD trusts the slot and
       takes a snapshot of the aim point before querying the muzzle. */
    uint32_t state=hudsvc_word(g_ecx+PC_ACTOR_PLAYER);
    g_eax=hudsvc_word(state+PC_PLAYER_TARGET);
    if (!g_eax || (hudsvc_word(g_ecx+PC_ACTOR_FLAGS)&FC_HUD_HIDE_RETICLE)) goto done;

    /* Keep all three points. A miss replaces the middle point with the
       original target. Only the last point controls sprite suppression. */
    for (unsigned i=0;i<3;i++) MEM32(target+4*i)=hudsvc_word(g_eax+PC_ACTOR_BOUND_CENTER+4*i);
    g_edx=source;
    g_eax=hudsvc_word(g_ecx+PC_ACTOR_PROXY);
    player_add(g_eax,PC_ACTOR_MODEL);
    g_eax+=PC_ACTOR_MODEL;
    HUDSVC_INVOKE(f,0x435382,FC_ENTRY(fc_guest_frame_socket),g_eax,0,source);
    g_ecx=hit;
    g_edx=target;
    g_eax=source;
    HUDSVC_INVOKE(f,0x43539c,FC_ENTRY(fc_guest_gridwalk),source,target,hit,0,1);
    if (!g_eax) {
        for (unsigned i=0;i<3;i++) MEM32(hit+4*i)=MEM32(target+4*i);
    }
    g_edx=hudsvc_word(PC_VIEW);
    for (unsigned point=0;point<3;point++) {
        for (unsigned axis=0;axis<3;axis++) {
            uint32_t input=hudsvc_word(source+12*point+4*axis);
            uint32_t eye=hudsvc_word(g_edx+HUD_VIEW_EYE+4*axis);
            if (axis==1) g_ebp=eye;
            g_edi=fc_hud_sight_axis(input,eye);
            hudsvc_store16(points+PC_POINT_BYTES*point+2*axis,g_edi);
        }
    }
    g_esi=0;
    g_ecx=points;
    g_eax=points;
    player_add(g_edx,HUD_VIEW_BASIS);
    g_edx+=HUD_VIEW_BASIS;
    HUDSVC_INVOKE(f,0x43541d,FC_ENTRY(fc_guest_model_vector),g_edx,points,points,3);
    g_ecx=sp+4;
    g_edx=points;
    HUDSVC_INVOKE(f,0x435431,FC_ENTRY(fc_guest_projectpoints),points,sp+4,3);
    g_eax=fc_frame_low8(g_eax,MEM8(sp+6));
    if (!(g_eax&FC_HUD_TARGET_CLIPPED)) {
        /* Commit the sprite even if clipping later rejects the line. */
        hud_target_sprite(points+2*PC_POINT_BYTES);
        g_eax=points+PC_POINT_BYTES;
        g_ecx=points;
        HUDSVC_INVOKE(f,0x4354c0,FC_ENTRY(fc_guest_clipviewline),points,points+PC_POINT_BYTES);
        if (g_eax&255) hud_sight_line(points);
    }
done:
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_ebx=MEM32(f+12);
    player_add(sp-60,60);
    g_esp=sp+4;
}
