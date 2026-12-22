/* PC HUD and results bindings. Draw, text, lookup and stream
   services use the live guest stack, including borrowed text storage. */
#include "core/play_session.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "rewrite_resultsvc_frame.h"
#include "rewrite_radio_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "native_meter.h"
#include "native_score.h"
#include "gameplay/combat/native_health.h"

enum {
    RS_SPLIT=0x511f54, RS_MODE=PC_PLAYER_OVERRIDE,
    RS_HARDWARE=0x511f90,
    RS_SIDE=0x511fa0,
    RS_FONT_INDEX=0x4a1fd0, RS_FONTS=0x4a1fd8, RS_FONT=0x4a28b8,
    RS_COLOUR_COUNT=0x4a28bc, RS_FONT_COUNT=0x4a28c0,
    RS_NUMBER=0x487428, RS_CLOCK_TEXT=0x48742c, RS_LEVEL=0x48b890,
    RS_PAIR=0x48b898, RS_POINTS=0x48b8a4
};

/* The reset owner jumps into the same palette setup as the standalone
   entry. Preserve the incoming caller's return word across the jump. */
static void rs_palette_setup(void) {
    static const struct { uint32_t site; uint8_t red,green,blue; } colours[]={
        {0x435c7e,0,0,0},    {0x435c8c,31,10,10},{0x435c9a,10,31,10},{0x435ca8,10,10,31},
        {0x435cb6,16,16,16},{0x435cc2,31,0,0},  {0x435cce,0,31,0},  {0x435cda,0,0,31},
        {0x435ce8,31,31,31},{0x435cf5,31,31,0}, {0x435d02,31,0,31}, {0x435d0f,0,31,31},
        {0x435d1c,24,16,0}, {0x435d29,20,0,20}, {0x435d36,0,20,20}, {0x435d44,19,25,25},
        {0x435d52,11,23,31},{0x435d60,31,31,31},{0x435d6e,31,31,31},{0x435d7c,31,31,31}
    };
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    player_test(g_esi=0);
    rs_store(RS_FONT,0);
    rs_store(RS_COLOUR_COUNT,0);
    rs_store(RS_FONT_COUNT,0);
    rs_store(PC_PENDING_SOUND,0);
    for (unsigned i=0;i<sizeof colours/sizeof *colours;++i) {
        RESULTSVC_INVOKE(sp-4,colours[i].site,FC_ENTRY(fc_guest_addpalette),
                         colours[i].red,colours[i].green,colours[i].blue);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_radioreset(void) {
    rs_store(PC_RADIO_FRAME,0);
    rs_palette_setup();
}
void fc_guest_resume_radioreset_0(void) { rs_palette_setup(); }

void fc_guest_hudnumber(void) {
    uint32_t sp=g_esp,local=sp-32;
    g_eax=MEM32(sp+4);
    player_sub(sp,32);
    g_ecx=local;
    RESULTSVC_INVOKE(local,0x436222,FC_ENTRY(fc_guest_bufferformat),local,RS_NUMBER,g_eax);
    uint32_t ink=MEM32(sp+16);
    g_eax=MEM32(sp+12);
    g_ecx=MEM32(sp+8);
    g_edx=local;
    RESULTSVC_INVOKE(local,0x43623e,FC_ENTRY(fc_guest_textdraw),local,g_ecx,g_eax,ink);
    player_add(local,32);
    g_esp=sp+4;
}

void fc_guest_pendingsound(void) {
    uint32_t sp=g_esp;
    player_test(g_eax=rs_word(PC_PENDING_SOUND));
    if (g_eax) {
        if ((int32_t)g_eax>0) {
            player_sub(g_eax,130);
            if (g_eax<130) RESULTSVC_INVOKE(sp,0x436265,FC_ENTRY(fc_guest_soundevent),g_eax,0);
        }
        rs_store(PC_PENDING_SOUND,0);
    }
    g_esp=sp+4;
}

void fc_guest_radioupdate(void) {
    uint32_t sp=g_esp,state=rs_word(PC_PHASE);
    player_sub(state,4);
    if (state==4) resultsvc_call(0x4359d9,FC_ENTRY(fc_guest_pendingsound),sp-4,0);
    RESULTSVC_INVOKE(sp,0x4359e3,FC_ENTRY(fc_guest_streamframe),PC_RADIO_STREAM);
    g_ecx=rs_al(g_ecx,MEM8(sp+4));
    rs_test8(g_ecx);
    rs_store(PC_RADIO_FRAME,g_eax);
    if (g_ecx&255) {
        player_test(g_eax);
        if (g_eax) {
            uint32_t players=rs_word(PC_PLAYER_COUNT);
            player_sub(players,1);
            if (players==1) {
                rs_side(1);
                RESULTSVC_INVOKE(sp,0x435a07,FC_ENTRY(fc_guest_radiostrips),0);
                rs_side(0);
            }
        }
    }
    g_esp=sp+4;
}

static void rs_radio_view(uint32_t camera,int restore) {
#if defined(FC_DESKTOP_PLAYER)
    if (MEM8(RS_SPLIT)) rs_side(restore?0:camera?-2:2);
#else
    (void)camera;
    (void)restore;
#endif
}
static uint32_t rs_radio_packet(void) {
    uint32_t p=rs_word(FC_DRAW_CURSOR);
    rs_store(FC_DRAW_CURSOR,p+FC_DRAW_PACKET_BYTES);
    return p;
}
static void rs_copy_strip(uint32_t dst,uint32_t src) {
    /* Each strip borrows 14 complete words from the previous strip,
       including the unmodified command padding. */
    for (unsigned i=0;i<14;i++) {
        uint32_t value=rs_word(src+4*i);
        rs_store(dst+4*i,value);
    }
}
static void rs_radio_region(uint32_t p,uint32_t camera) {
    uint32_t players=rs_word(PC_PLAYER_COUNT);
    int narrow=players!=1;
    player_sub(players,1);
    if (players==2) {
        uint32_t split=rs_byte(RS_SPLIT);
        rs_compare8(split,0);
        narrow=split!=0;
    }
    if (narrow) {
        player_sub(camera,0);
        g_edx=rs_al(g_edx,32);
    }
    rs_store8(p+8,narrow&&camera?32:0);
    rs_store8(p+9,0);
    rs_store8(p+10,narrow?32:64);
}
static void rs_radio_trim(uint32_t p,uint32_t camera) {
    uint32_t players=rs_word(PC_PLAYER_COUNT);
    player_sub(players,1);
    if (players!=1) {
        player_sub(camera,1);
        if (camera!=1) {
            player_sub(players,2);
            if (players!=2) return;
            uint32_t split=rs_byte(RS_SPLIT);
            rs_compare8(split,0);
            if (split) return;
        }
    }
    uint32_t width=rs_byte(p+10);
    player_flags(FK_NARROW(FK_DEC,24),width<<24,1u<<24,g_flag_cf);
    rs_store8(p+10,width-1);
}

void fc_guest_radiostrips(void) {
    uint32_t sp=g_esp,camera=MEM32(sp+4);
    rs_radio_view(camera,0);
    rs_save(sp);
    g_eax=rs_word(PC_RADIO_FRAME);
    g_ecx=0;
    player_sub(g_eax,0);
    if (!g_eax) goto done;
    uint32_t hidden=rs_word(0x511c10);
    player_sub(hidden,0);
    if (hidden) goto done;
    uint32_t split=rs_byte(RS_SPLIT);
    g_ebp=camera;
    g_edi=split?(camera?0:128):254;
    int hardware=(int32_t)rs_word(RS_HARDWARE)>0;
    uint32_t p=rs_radio_packet();
    rs_store(p,0);
    rs_store8(p+4,0x85);
    rs_radio_region(p,camera);
    if (hardware) {
        g_eax=p;
        g_edx=2*g_edi;
        rs_store8(p+11,48);
        rs_store16(p+40,g_edx);
        rs_store16(p+42,380);
        rs_store8(p+6,0);
        rs_store8(p+7,13);
    } else {
        g_ebx=rs_al(g_ebx,64);
        g_esi=p;
        rs_store8(p+11,12);
        rs_radio_trim(p,camera);
        g_eax=2*g_edi;
        rs_store16(p+42,380);
        rs_store16(p+40,g_eax);
        rs_store8(p+6,0);
        rs_store8(p+5,7);
        resultsvc_call(0x435936,FC_ENTRY(fc_guest_streampalette),sp-20,0);
        rs_store(p+16,g_eax);
        rs_store(p+20,rs_word(PC_RADIO_FRAME));
        rs_store8(p+7,13);
        for (unsigned i=1;i<4;i++) {
            uint32_t next=rs_radio_packet();
            rs_copy_strip(next,p);
            uint32_t u=rs_byte(next+8),y=rs_half(next+42);
            rs_store16(next+42,y+24);
            rs_store8(next+8,u+64);
            if (i==2) g_edx=next;
            if (i==3) {
                g_edx=rs_al(g_edx,u+64);
                player_flags(FK_NARROW(FK_ADD,16),y<<16,24u<<16,y+24>65535);
            }
            p=next;
        }
        g_ecx=0;
        g_eax=p;
    }
done:
    rs_restore(sp);
    rs_radio_view(camera,1);
    g_esp=sp+4;
}

/* Re-read the active mode across both icon and text boundaries. The
   offset at sp-4 walks the three pairs of signed counts. */
static void rs_counter(uint32_t sp) {
    uint32_t top=sp-20;
    g_edx=rs_al(g_edx,rs_byte(pc_weapon_id(g_ebp,g_ebx)));
    RESULTSVC_INVOKE(top,0x459f68,FC_ENTRY(fc_guest_firelookup),g_edx);
    g_eax=rs_i8(g_ebp+0xc1);
    g_edi=0;
    if (!rs_byte(RS_MODE+g_eax)) {
        uint32_t ptr=MEM32(sp-4);
        int32_t count=(int16_t)rs_half(ptr);
        if (fc_ready_bank((int16_t)count)==FC_AMMO_BOOST) {
            uint32_t offset=rs_word(PC_MISSION_CLOCK)&64?0u-3u:0;
            g_edi=1;
            g_eax=(uint32_t)count;
            g_ecx=ptr;
            g_edx=offset+12;
            player_add(offset,12);
            RESULTSVC_INVOKE(top,0x459fb2,FC_ENTRY(fc_guest_hudnumber),g_eax,g_esi,218,g_edx);
        }
    }
    g_ecx=rs_i8(g_ebp+0xc1);
    uint32_t mode=rs_byte(RS_MODE+g_ecx);
    if (mode) rs_test8(mode);
    else player_test(g_edi);
    g_eax=fc_boost_icon(mode,g_edi);
    g_edx=g_esi-17;
    RESULTSVC_INVOKE(top,0x459fe3,FC_ENTRY(fc_guest_metericon),g_ebx,g_eax,g_edx,236);
    g_eax=rs_i8(g_ebp+0xc1);
    mode=rs_byte(RS_MODE+g_eax);
    rs_test8(mode);
    if (fc_counter_bank(mode)==FC_AMMO_BOOST) {
        g_ecx=MEM32(sp-4);
        g_eax=rs_i16(g_ecx);
    } else {
        g_ecx=rs_al(g_ecx,0);
        g_edx=MEM32(sp-4);
        g_eax=rs_i16(g_edx-PC_AMMO_BANK_BYTES);
    }
    RESULTSVC_INVOKE(top,0x45a016,FC_ENTRY(fc_guest_hudnumber),g_eax,g_esi,228,8);
}

static int rs_opposing_badge(uint32_t sp) {
    g_eax=rs_word(PC_CAPTAIN_ACTOR);
    player_test(g_eax);
    if (g_eax) return 1;
    g_ecx=rs_word(PC_SESSION);
    uint32_t kind=rs_word(g_ecx+PC_SESSION_MODE);
    player_sub(kind,1);
    if (kind!=1) return 0;
    g_eax=rs_byte(RS_SPLIT);
    rs_test8(g_eax);
    if (g_eax) return 0;
    g_eax=rs_word(RS_SIDE);
    player_test(g_eax);
    if ((int32_t)g_eax<0) return 0;
    g_edx=MEM32(sp+4);
    uint32_t data=rs_word(g_edx+0xac),slot=rs_byte(data+0xc1);
    g_eax=rs_al(data,slot);
    if (!slot) {
        g_edx=rs_word(g_ecx+8);
        player_test(g_edx);
        if ((int32_t)g_edx>0) return 1;
    }
    rs_test8(slot);
    if ((int8_t)slot<=0) return 0;
    g_eax=rs_word(g_ecx+0x98);
    player_test(g_eax);
    return (int32_t)g_eax>0;
}

void fc_guest_hudcounters(void) {
    uint32_t sp=g_esp;
    rs_save(sp-4);
    g_eax=MEM32(sp+4);
    g_ebp=rs_word(g_eax+0xac);
    player_test(g_ebx=0);
    g_esi=41;
    g_ecx=pc_ammo(g_ebp,0,FC_AMMO_BOOST);
    MEM32(sp-4)=g_ecx;
    while (g_esi<164) {
        rs_counter(sp);
        g_edx=MEM32(sp-4)+2;
        g_esi+=41;
        ++g_ebx;
        player_sub(g_esi,164);
        MEM32(sp-4)=g_edx;
    }
    g_eax=rs_i8(g_ebp+0xc1);
    player_test(0);
    g_ecx=rs_byte(RS_MODE+g_eax);
    RESULTSVC_INVOKE(sp-20,0x45a052,FC_ENTRY(fc_guest_metericon),UINT32_MAX,g_ecx,2,236);
    if (rs_opposing_badge(sp)) {
        rs_side(1);
        RESULTSVC_INVOKE(sp-20,0x45a0b8,FC_ENTRY(fc_guest_metericon),UINT32_MAX,0,304,236);
        rs_side(-1);
    }
    rs_restore(sp-4);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_fontdepth(void) {
    uint32_t extra=rs_byte(MEM32(g_esp+4))==0x44?0:3;
    g_eax=extra+1;
    player_flags(FK_INC,extra,1,0);
    g_esp+=4;
}

static void rs_font_choice(uint32_t index) {
    g_eax=index;
    if (!index) player_test(0);
    g_esp+=4;
}
void fc_guest_modefont(void) {
    static const uint8_t slots[]={0,0,1,1,2,3,4,5,5,6,6};
    uint32_t scale=rs_word(0x511e58);
    player_sub(scale,10);
    if (scale<=10) FC_SWITCH(0x435ae8+4*scale);
    rs_font_choice(scale<=10?slots[scale]:2);
}
void fc_guest_resume_modefont_0(void) { rs_font_choice(0); }
void fc_guest_resume_modefont_1(void) { rs_font_choice(1); }
void fc_guest_resume_modefont_2(void) { rs_font_choice(3); }
void fc_guest_resume_modefont_3(void) { rs_font_choice(4); }
void fc_guest_resume_modefont_4(void) { rs_font_choice(5); }
void fc_guest_resume_modefont_5(void) { rs_font_choice(6); }
void fc_guest_resume_modefont_6(void) { rs_font_choice(2); }

/* Transparent index zero, then fifteen opaque white words. Seven dword
   writes begin at byte two, followed by one halfword at byte thirty. */
static void rs_font_white(uint32_t local) {
    MEM16(local)=0;
    for (unsigned offset=2;offset<30;offset+=4) {
        MEM16(local+offset)=0x7fff;
        MEM16(local+offset+2)=0x7fff;
    }
}
void fc_guest_fontupload(void) {
    uint32_t sp=g_esp,local=sp-32;
    g_eax=rs_word(RS_HARDWARE);
    if ((int32_t)g_eax>0) {
        MEM32(local-4)=g_edi;
        rs_font_white(local);
        uint32_t font=rs_word(RS_FONT);
        rs_store16(local+30,0x7fff);
        uint32_t image=rs_word(font+20);
        uint32_t pitch=rs_i16(font+14);
        uint32_t height=rs_i16(image+6);
        g_ecx=rs_i16(image+4);
        g_edx=local;
        g_edi=sp;
        g_eax=image+16;
        player_add(image,16);
        RESULTSVC_INVOKE(local-4,0x435a5f,FC_ENTRY(fc_guest_textureupload),g_eax,local,g_ecx,height,pitch,4,13,0,0);
        g_edi=MEM32(local-4);
    }
    player_add(local,32);
    g_esp=sp+4;
}

void fc_guest_fontselect(void) {
    uint32_t sp=g_esp,index=MEM32(sp+4);
    g_ecx=rs_word(RS_FONT_COUNT);
    if ((int32_t)index>=(int32_t)g_ecx) {
        rs_test8(0);
        g_eax=index&~255u;
    } else {
        rs_store(RS_FONT_INDEX,index);
        g_eax=index;
        g_ecx=71*index;
        g_edx=RS_FONTS+4*g_ecx;
        player_sub(72*index,index);
        rs_store(RS_FONT,g_edx);
        resultsvc_call(0x435a98,FC_ENTRY(fc_guest_fontupload),sp-4,0);
        g_eax=rs_al(g_eax,1);
    }
    g_esp=sp+4;
}

void fc_guest_fonthandle(void) {
    uint32_t sp=g_esp,resource=MEM32(sp+4);
    g_eax=rs_word(resource);
    RESULTSVC_INVOKE(sp,0x435b28,FC_ENTRY(fc_guest_fontregister),g_eax,resource);
    g_esp=sp+4;
}

static void rs_glyphs(uint32_t font,uint32_t data,uint32_t resource,uint32_t image) {
    rs_store(font+24,resource);
    rs_store16(font+2,rs_i8(data+18));
    rs_store16(font+4,rs_i8(data+19));
    rs_store16(font+6,0);
    uint32_t length=rs_half(data+10);
    rs_store(font+20,image);
    rs_store16(font+12,length);
    uint32_t glyph=data+rs_word(data+20);
    int32_t count=(int16_t)rs_half(font+12);
    rs_compare16((uint32_t)count,0);
    rs_store(font+16,glyph);
    rs_store16(font+8,0);
    rs_store16(font+10,0);
    /* Preserve the second width read and the original signed bounds.
       Duplicate character codes select their last record. */
    for (int32_t k=0;k<count;k++,glyph+=11) {
        uint32_t code=rs_byte(glyph);
        rs_store8(font+28+code,(uint32_t)k);
        uint32_t width=rs_byte(glyph+2);
        rs_store16(font+10,rs_half(font+10)+width);
        int32_t x=(int32_t)rs_byte(glyph+2);
        if (x>(int16_t)rs_half(font+8)) rs_store16(font+8,(uint32_t)x);
        int32_t y=(int32_t)rs_byte(glyph+3);
        if (y>(int16_t)rs_half(font+6)) rs_store16(font+6,(uint32_t)y);
        count=(int16_t)rs_half(font+12);
        player_sub((uint32_t)k+1,(uint32_t)count);
    }
    int32_t sum=(int16_t)rs_half(font+10);
    int32_t divisor=(int16_t)rs_half(font+12);
    /* Original positive counts and signed negative probes divide here.
       Match the private runtime's IDIV fallback for a malformed zero. */
    g_eax=divisor?(uint32_t)(sum/divisor):0;
    g_edx=divisor?(uint32_t)(sum%divisor):0;
    g_ecx=(uint32_t)divisor;
    rs_store16(font+10,g_eax);
}

void fc_guest_fontregister(void) {
    uint32_t sp=g_esp;
    g_eax=rs_word(RS_FONT_COUNT);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    player_sub(g_eax,8);
    if ((int32_t)g_eax<8) {
        uint32_t data=MEM32(sp+4);
        g_edi=data+rs_word(data+28);
        g_esi=RS_FONTS+284*g_eax;
        rs_glyphs(g_esi,data,MEM32(sp+8),g_edi);
        RESULTSVC_INVOKE(sp-8,0x435bfb,FC_ENTRY(fc_guest_fontdepth),g_edi);
        rs_store16(g_esi,g_eax);
        RESULTSVC_INVOKE(sp-8,0x435c07,FC_ENTRY(fc_guest_fontdepth),g_edi);
        g_edx=rs_i16(g_edi+4);
        uint32_t pitch=(uint32_t)((int32_t)(g_eax*g_edx+31)>>3)&~3u;
        rs_store16(g_esi+14,pitch);
        g_eax=rs_word(RS_FONT_COUNT)+1;
        player_sub(g_eax,1);
        rs_store(RS_FONT_COUNT,g_eax);
        if (g_eax==1) RESULTSVC_INVOKE(sp-8,0x435c34,FC_ENTRY(fc_guest_fontselect),0);
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

enum {
    RS_STRINGS=0x4871c4, RS_RESULTS=0x4996d4,
    RS_BOARD_BYTES=200, RS_BOARD_CURSOR=4, RS_BOARD_LOSS=8, RS_BOARD_HEADER_WORDS=3,
    RS_SPACE=25, RS_SHORT=26, RS_END=27, RS_STAT=64,
    RS_FIRST_TIME=15
};

/* The selector's numeric slot is cached independent of the string that
   follows. Both numeric layouts borrow the same sixteen-byte local. */
static void rs_row_value(uint32_t top) {
    uint32_t local=top+16;
    g_edx=rs_word(g_ecx+RS_BOARD_CURSOR)+1;
    player_sub(g_esi,RS_FIRST_TIME);
    rs_store(g_ecx+RS_BOARD_CURSOR,g_edx);
    if ((int32_t)g_esi<RS_FIRST_TIME) {
        g_edx=local;
        RESULTSVC_INVOKE(top,0x408591,FC_ENTRY(fc_guest_bufferformat),local,RS_NUMBER,g_eax);
    } else {
        /* Round ticks before splitting the signed minutes and seconds.
           Preserve the correction bit of the final division. */
        int32_t seconds=(int32_t)(g_eax+150)/300;
        g_esi=60;
        g_ecx=local;
        g_eax=seconds<0;
        g_edx=(uint32_t)(seconds/60);
        player_add(g_edx-g_eax,g_eax);
        RESULTSVC_INVOKE(top,0x408578,FC_ENTRY(fc_guest_bufferformat),local,RS_CLOCK_TEXT,g_edx,(uint32_t)(seconds%60));
    }
    g_esi=local;
}
static void rs_row_draw(uint32_t top) {
    /* Colour and y remain on the stack across the width measurement. */
    MEM32(top-4)=g_ebp;
    MEM32(top-8)=g_edi;
    RESULTSVC_INVOKE(top-8,0x4085aa,FC_ENTRY(fc_guest_textwidth),g_esi);
    uint32_t x=MEM32(top+44);
    g_edx=(int32_t)g_eax<0?3:0;
    g_eax=(uint32_t)((int32_t)g_eax/4);
    player_sub(x,g_eax);
    g_ecx=x-g_eax;
    MEM32(top-12)=g_ecx;
    MEM32(top-16)=g_esi;
    resultsvc_call(0x4085c3,FC_ENTRY(fc_guest_textdraw),top-20,4);
}
static void rs_row_return(uint32_t local) {
    g_edi=MEM32(local-8);
    g_esi=MEM32(local-4);
    player_add(local,16);
    g_esp=local+20;
}
typedef enum { RS_COMMAND, RS_VALUE, RS_TITLE, RS_DRAW, RS_NEXT } ResultsRowStage;
static void rs_results_row(uint32_t top,ResultsRowStage start) {
    switch (start) {
    case RS_COMMAND:break;
    case RS_VALUE:goto value;
    case RS_TITLE:goto title;
    case RS_DRAW:goto draw;
    case RS_NEXT:goto next;
    }
    for (;;) {
        if (g_esi==RS_SHORT) { g_edi-=4; goto next; }
        if (g_esi==RS_SPACE) goto next;
        player_sub(g_esi,RS_STAT);
        if ((int32_t)g_esi<RS_STAT) goto title;
        g_ecx=rs_word(RS_RESULTS);
        g_esi-=RS_STAT;
        uint32_t cached=rs_word(g_ecx);
        player_sub(cached,0);
        if (cached) {
            uint32_t cursor=rs_word(g_ecx+RS_BOARD_CURSOR);
            g_eax=rs_word(g_ecx+4*cursor);
        } else {
            g_edx=MEM32(top+36);
            RESULTSVC_INVOKE(top,0x408508,FC_ENTRY(fc_guest_playervalue),g_edx,g_esi);
            g_ecx=rs_word(RS_RESULTS);
            g_edx=rs_word(g_ecx+RS_BOARD_CURSOR);
            rs_store(g_ecx+4*g_edx,g_eax);
            g_ecx=rs_word(RS_RESULTS);
        }
value:
        rs_row_value(top);
        goto draw;
title:
        g_eax=rs_word(RS_STRINGS);
        g_esi=rs_word(g_eax+4*g_esi);
draw:
        rs_row_draw(top);
next:
        g_edi+=9;
        g_edx=rs_byte(++g_ebx);
        g_esi=g_edx;
        if (g_esi==RS_END) break;
    }
    g_ebx=MEM32(top);
    g_ebp=MEM32(top+4);
    rs_row_return(top+16);
}

void fc_guest_resultsrow(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+8);
    g_ecx=rs_byte(g_eax);
    MEM32(sp-20)=g_esi;
    MEM32(sp-24)=g_edi;
    g_esi=g_ecx;
    g_edi=33;
    if (g_esi==RS_END) {
        rs_row_return(sp-16);
        return;
    }
    MEM32(sp-28)=g_ebp;
    g_ebp=MEM32(sp+16);
    MEM32(sp-32)=g_ebx;
    g_ebx=g_eax;
    rs_results_row(sp-32,RS_COMMAND);
}
void fc_guest_resume_resultsrow_0(void) { rs_results_row(g_esp,RS_COMMAND); }
void fc_guest_resume_resultsrow_1(void) { rs_results_row(g_esp,RS_VALUE); }
void fc_guest_resume_resultsrow_2(void) { rs_results_row(g_esp,RS_TITLE); }
void fc_guest_resume_resultsrow_3(void) { rs_results_row(g_esp,RS_DRAW); }
void fc_guest_resume_resultsrow_4(void) { rs_results_row(g_esp,RS_NEXT); }

/* Precinct Assault enters the board after vl_advance_mission_countdown.
   The map chooses how region contacts become a result. A script word can
   also request radio speech, so a single user variable cannot identify a
   winner across maps. The first draw reads both session result words.

   The header stores a statistics-ready flag, the next statistic index
   and a loss on equality. Only a solo win advances the live level here. */
static void rs_begin_board(uint32_t top) {
    g_eax=rs_word(RS_RESULTS);
    player_test(g_eax);
    if (!g_eax) {
        RESULTSVC_INVOKE(top,0x4080b4,FC_ENTRY(fc_guest_poolalloc),RS_BOARD_BYTES,3);
        rs_store(RS_RESULTS,g_eax);
        rs_store(g_eax,0);
        uint32_t mission=rs_word(PC_SESSION);
        g_ecx=rs_word(mission+PC_SESSION_RESULT_A);
        g_esi=rs_word(mission+PC_SESSION_RESULT_B);
        g_edx=!fc_assault_won(g_ecx,g_esi);
        rs_store(rs_word(RS_RESULTS)+RS_BOARD_LOSS,g_edx);
        if (rs_word(PC_PLAYER_COUNT)==1) {
            mission=rs_word(PC_SESSION);
            g_eax=rs_word(RS_STRINGS);
            g_edx=rs_word(mission+PC_SESSION_LEVEL)+1;
            uint32_t title=rs_word(g_eax+8);
            g_ecx=title+6;
            player_add(title,6);
            RESULTSVC_INVOKE(top,0x408107,FC_ENTRY(fc_guest_bufferformat),g_ecx,0x487420,g_edx);
            g_edx=rs_word(RS_RESULTS);
            if (!rs_word(g_edx+RS_BOARD_LOSS)) {
                uint32_t level=rs_word(PC_SESSION)+PC_SESSION_LEVEL;
                rs_store(level,rs_word(level)+1);
            }
        }
    }
    rs_store(rs_word(RS_RESULTS)+RS_BOARD_CURSOR,RS_BOARD_HEADER_WORDS);
    g_ecx=rs_word(PC_PLAYER_ACTORS);
    uint32_t captain=rs_word(PC_CAPTAIN_ACTOR);
    g_edi=rs_word(g_ecx+PC_ACTOR_PLAYER);
    if (captain) g_esi=0;
    else {
        g_edx=rs_word(PC_PLAYER_ACTORS+4);
        g_esi=rs_word(g_edx+PC_ACTOR_PLAYER);
    }
    player_test(0);
    g_eax=g_edi+PC_PLAYER_ACTIONS;
    RESULTSVC_INVOKE(top,0x40815b,FC_ENTRY(fc_guest_write_actor_action_mask),g_eax,0);
    player_test(g_esi);
    if (g_esi) {
        g_ecx=g_esi+PC_PLAYER_ACTIONS;
        RESULTSVC_INVOKE(top,0x40816d,FC_ENTRY(fc_guest_write_actor_action_mask),g_ecx,1);
    }
}

static void rs_center_title(uint32_t top,uint32_t measure,uint32_t draw,uint32_t string,
                            uint32_t left,uint32_t width,uint32_t y,uint32_t ink) {
    MEM32(top-4)=ink;
    MEM32(top-8)=y;
    RESULTSVC_INVOKE(top-8,measure,FC_ENTRY(fc_guest_textwidth),string);
    uint32_t remaining=width-g_eax;
    if (y==210) g_ecx=remaining;
    g_edx=(int32_t)remaining<0?3:0;
    uint32_t half=(uint32_t)((int32_t)remaining/4);
    player_add(half,left);
    g_eax=half+left;
    MEM32(top-12)=g_eax;
    MEM32(top-16)=string;
    resultsvc_call(draw,FC_ENTRY(fc_guest_textdraw),top-20,4);
}

static void rs_board_titles(uint32_t top) {
    RESULTSVC_INVOKE(top,0x408187,FC_ENTRY(fc_guest_meterpanel),1,20,62,600,356,1);
    RESULTSVC_INVOKE(top,0x4081a1,FC_ENTRY(fc_guest_meterpanel),0x6000,20,38,300,24,1);
    RESULTSVC_INVOKE(top,0x4081bb,FC_ENTRY(fc_guest_meterpanel),0x18,320,38,300,24,1);
    g_edx=rs_word(RS_RESULTS);
    g_ecx=rs_word(RS_STRINGS);
    g_ebx=rs_al(g_ebx,rs_byte(g_edx+RS_BOARD_LOSS));
    rs_test8(g_ebx);
    g_eax=(g_ebx&255)!=0;
    g_ebp=rs_word(g_ecx+4*g_eax);
    rs_center_title(top,0x4081e1,0x408200,g_ebp,10,300,20,8);
    g_ecx=rs_word(RS_STRINGS);
    rs_test8(g_ebx);
    g_eax=!(g_ebx&255);
    g_ebx=rs_word(g_ecx+4*g_eax);
    rs_center_title(top,0x40821d,0x40823e,g_ebx,160,300,20,8);
    g_eax=rs_word(PC_PLAYER_COUNT);
    g_ebp=1;
    player_sub(g_eax,1);
    if (g_eax==1) {
        uint32_t clock=rs_word(PC_MISSION_CLOCK);
        g_eax=rs_word(RS_STRINGS);
        g_ebx=rs_word(g_eax+8);
        g_ecx=clock&32?8:2;
        player_add(g_ecx-2,2);
        rs_center_title(top,0x408273,0x408292,g_ebx,10,600,20,g_ecx);
    }
}

static void rs_board_columns(uint32_t top) {
    static const struct { uint32_t site,script; uint16_t x; uint8_t owner,ink; } columns[]={
        {0x4082a8,0x4871c8,160,0,9},
        {0x4082bb,0x4871e0,40,0,2}, {0x4082d1,0x4871e0,280,0,2},
        {0x4082e4,0x4871f0,100,0,2},{0x4082fa,0x4871f0,220,0,2},
        {0x40830c,0x487200,40,1,8}, {0x40831e,0x487210,70,1,8}, {0x408330,0x487228,100,1,8},
        {0x408345,0x487200,280,2,8},{0x40835a,0x487210,250,2,8},{0x40836f,0x487228,220,2,8}
    };
    uint32_t owners[]={0,g_edi,g_esi};
    for (unsigned i=0;i<sizeof columns/sizeof *columns;i++) {
        RESULTSVC_INVOKE(top,columns[i].site,FC_ENTRY(fc_guest_resultsrow),owners[columns[i].owner],
                         columns[i].script,columns[i].x,columns[i].ink);
    }
}

static void rs_board_prompt(uint32_t top) {
    RESULTSVC_INVOKE(top,0x40838b,FC_ENTRY(fc_guest_meterpanel),0x300,20,418,600,24,1);
    g_eax=rs_word(RS_SIDE);
    player_test(g_eax);
    if ((int32_t)g_eax>=0) {
        g_eax=rs_word(RS_STRINGS);
        g_ebx=rs_word(g_eax+96);
    } else {
        g_ecx=rs_word(RS_RESULTS);
        g_eax=rs_word(g_ecx+RS_BOARD_LOSS);
        player_test(g_eax);
        if (g_eax) g_eax=22;
        else {
            uint32_t count=rs_word(PC_PLAYER_COUNT);
            player_sub(count,1);
            g_eax=count==1?23:22;
        }
        g_edx=rs_word(RS_STRINGS);
        g_ebx=rs_word(g_edx+4*g_eax);
    }
    rs_center_title(top,0x4083d7,0x4083f6,g_ebx,10,600,210,8);
}

/* Mode 13 leaves the current screen in place. The other exits publish
   their new mode on opposite sides of the final cache-pointer read. */
static unsigned rs_board_exit(void) {
    g_eax=rs_word(g_edi+0x48);
    if (g_eax && (!g_esi || rs_word(g_esi+0x48))) {
        g_ecx=rs_word(g_edi+PC_PLAYER_MAP_STATE);
        if (g_ecx) {
            player_test(g_esi);
            if (!g_esi) return FC_PHASE_BOARD;
            g_ecx=rs_word(g_esi+PC_PLAYER_MAP_STATE);
            player_test(g_ecx);
            if (g_ecx) return FC_PHASE_BOARD;
        }
    }
    g_ecx=rs_word(RS_SIDE);
    if ((int32_t)g_ecx>=0) {
        uint32_t owner=g_ecx&15?g_esi:g_edi;
        player_test(owner);
        if (!owner) return FC_PHASE_BOARD;
        if (g_ecx&15) g_eax=rs_word(g_esi+0x48);
        player_test(g_eax);
        return g_eax?FC_PHASE_BOARD:FC_PHASE_LEAVE;
    }
    g_eax=rs_word(g_edi+PC_PLAYER_MAP_STATE);
    player_test(g_eax);
    if (!g_eax) return FC_PHASE_RELOAD;
    player_test(g_esi);
    if (g_esi) {
        g_eax=rs_word(g_esi+PC_PLAYER_MAP_STATE);
        player_test(g_eax);
        if (!g_eax) return FC_PHASE_RELOAD;
    }
    return FC_PHASE_LEAVE;
}

void fc_guest_resultsboard(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_pa_result();
#endif
    uint32_t sp=g_esp,top=sp-16;
    rs_save(sp);
    rs_begin_board(top);
    rs_board_titles(top);
    rs_board_columns(top);
    rs_board_prompt(top);
    unsigned mode=rs_board_exit();
    if (mode==FC_PHASE_RELOAD) rs_store(PC_PHASE,mode);
    g_edx=rs_word(RS_RESULTS);
    if (mode==FC_PHASE_LEAVE) rs_store(PC_PHASE,mode);
    rs_store(g_edx,1);
    rs_restore(sp);
    g_esp=sp+4;
}

static void rs_health(uint32_t top) {
    uint32_t data=rs_word(g_ebx+PC_ACTOR_PLAYER);
    uint32_t meter=pc_player_meter(data,0);
    uint32_t product=rs_word(meter+PC_METER_SCALE);
    product*=rs_word(meter+PC_METER_CURRENT);
    FcMeterFill fill=fc_meter_fill(product,1);
    g_eax=fill.rounded;
    g_esi=(uint32_t)fill.extent;
    if ((int16_t)rs_half(data+PC_PLAYER_PROTECTION)>0 && (rs_byte(PC_MISSION_CLOCK)&128)) {
        g_ecx=rs_byte(meter+PC_METER_BAND)<FC_METER_HIGH;
        player_sub(0,0u-g_ecx);
        RESULTSVC_INVOKE(top,0x434d53,FC_ENTRY(fc_guest_meterbar),2,218,g_esi,0,64,127,g_ecx);
    } else {
        uint32_t current=rs_i16(g_ebx+PC_ACTOR_HEALTH);
        g_edi=rs_i16(g_ebx+PC_ACTOR_MAX_HEALTH);
        FcMeterColour colour=fc_meter_colour((int32_t)current,(int32_t)g_edi,1);
        uint32_t warning=rs_byte(meter+PC_METER_BAND)<FC_METER_HIGH;
        g_eax=colour.ratio;
        g_ecx=colour.green;
        g_edx=colour.red;
        player_add(g_edx-127,127);
        RESULTSVC_INVOKE(top,0x434d53,FC_ENTRY(fc_guest_meterbar),5,218,g_esi,g_edx,g_ecx,colour.blue,warning);
    }
}

static void rs_hud_notice(uint32_t top) {
    g_eax=rs_word(g_ebx+0xac);
    if ((int16_t)rs_half(g_eax+0xae)<=0) return;
    g_ecx=rs_word(0x48b7fc);
    g_edx=rs_byte(g_eax+0xa4);
    g_esi=rs_word(g_ecx+4*g_edx);
    g_ecx=rs_al(g_ecx,rs_byte(g_eax+0xc1));
    rs_compare8(g_ecx,1);
    if ((uint8_t)g_ecx==1) {
        g_eax=rs_al(g_eax,rs_byte(RS_SPLIT));
        rs_test8(g_eax);
        if ((uint8_t)g_eax) {
            RESULTSVC_INVOKE(top,0x434dae,FC_ENTRY(fc_guest_textwidth),g_esi);
            g_edx=(uint32_t)((int32_t)g_eax/2);
            player_sub(158,g_edx);
            g_eax=158-g_edx;
        } else g_eax=2;
    } else g_eax=2;
    RESULTSVC_INVOKE(top,0x434dd1,FC_ENTRY(fc_guest_textdraw),g_esi,g_eax,60,8);
}

static void rs_divider(uint32_t top) {
    g_eax=rs_word(PC_PLAYER_COUNT);
    g_ebp=1;
    if ((int32_t)g_eax<=1) return;
    g_eax=rs_word(g_ebx+0xac);
    g_ecx=rs_al(g_ecx,rs_byte(g_eax+0xc1));
    if ((uint8_t)g_ecx) return;
    g_eax=rs_al(g_eax,rs_byte(RS_SPLIT));
    rs_test8(g_eax);
    if ((uint8_t)g_eax) {
        rs_side(2);
        RESULTSVC_INVOKE(top,0x434e11,FC_ENTRY(fc_guest_meterpanel),g_ebp,318,0,2,480,0);
        rs_side(0);
    }
}

/* Byte offsets in the live mission and the HUD frame. The formatted
   text occupies 32 bytes. The incoming actor argument is reused as
   default ink after the opposing points have been formatted. */
enum {
    RS_SESSION_PAIR_ONE=0x6c, RS_SESSION_PAIR_TWO=PC_SESSION_CPU_GROUND,
    RS_SESSION_TOTAL_ONE=0x84, RS_SESSION_TOTAL_TWO=0x88,
    RS_HUD_TEXT=16, RS_ACTOR_OR_INK=52
};

static uint32_t rs_score_flash(uint32_t points) {
    if (!fc_score_can_flash((int32_t)points)) return 0;
    if (!fc_score_bright(rs_byte(PC_MISSION_CLOCK))) return 0;
    g_eax=rs_word(PC_SESSION);
    g_ecx=rs_word(g_eax+RS_SESSION_TOTAL_ONE);
    g_edx=rs_word(g_eax+RS_SESSION_TOTAL_TWO);
    FcScoreFlash flash=fc_score_flash(g_ecx,g_edx);
    g_ecx=flash.total;
    return flash.active;
}

/* EDI carries the text margin across both scores. The six saved entries
   join with different arguments already pushed. Do not recalculate a
   margin, ink or formatted line at a later entry. */
typedef enum {
    RS_FIRST_POINTS, RS_RIGHT_PAIR, RS_DRAW_PAIR, RS_OTHER_POINTS,
    RS_OTHER_STYLE, RS_OTHER_PAIR, RS_OTHER_METER
} HudStage;

static HudStage rs_primary_score(uint32_t top) {
    uint32_t local=top+RS_HUD_TEXT;
    g_ecx=rs_word(g_ebx+PC_ACTOR_PLAYER);
    g_edx=(uint32_t)fc_score_slot(rs_byte(g_ecx+PC_PLAYER_INDEX));
    g_edi=rs_word(g_eax+PC_SESSION_POINTS+4*g_edx);
    g_eax=local;
    RESULTSVC_INVOKE(top,0x434e43,FC_ENTRY(fc_guest_bufferformat),local,RS_POINTS,g_edi);
    g_esi=rs_score_flash(g_edi);

    /* Reopen the player after formatting. The view and ink share this
       second slot sample even if a later draw changes the player. */
    uint32_t count=rs_word(PC_PLAYER_COUNT);
    uint32_t extra=fc_score_extra((int32_t)g_edi);
    g_eax=extra;
    g_ecx=rs_al(count,rs_byte(RS_SPLIT));
    uint32_t margin=fc_score_margin(count,(uint8_t)g_ecx);
    g_edi=margin;
    g_edx=rs_word(g_ebx+PC_ACTOR_PLAYER);
    FcScoreView view=fc_score_view(rs_byte(g_edx+PC_PLAYER_INDEX),(uint8_t)g_ecx);
    FcScorePanel points=fc_score_panel(FC_SCORE_POINTS,view.left,margin,extra);
    if (view.left) {
        rs_test8(g_ecx);
        g_ecx=points.width;
        RESULTSVC_INVOKE(top,0x434fd9,FC_ENTRY(fc_guest_meterpanel),g_ebp,points.x,points.y,g_ecx,points.height,g_ebp);
    } else {
        player_sub(g_edi,g_eax);
        g_ebp=points.offset;
        if (!view.second) {
            g_eax=points.width;
            g_ecx=points.x;
        } else {
            g_ecx=points.width;
            g_edx=points.x;
        }
        RESULTSVC_INVOKE(top,view.second?0x434f58:0x434ed0,FC_ENTRY(fc_guest_meterpanel),
                         1,points.x,points.y,points.width,points.height,1);
    }
    FcScoreText label=fc_score_text(FC_SCORE_POINTS,view.left,g_ebp);
    if (!view.left) g_ebp=label.x;
    if (view.second && !view.left) g_eax=local;
    else g_edx=local;
    g_esi=fc_score_ink(view.second,g_esi!=0);
    if (view.second) player_add(g_esi-FC_SCORE_SECOND_INK,FC_SCORE_SECOND_INK);
    else player_flags(FK_INC,g_esi-FC_SCORE_FIRST_INK,1,0);
    RESULTSVC_INVOKE(top,view.left?0x434ff5:view.second?0x434f79:0x434eef,FC_ENTRY(fc_guest_textdraw),
                     local,label.x,label.y,g_esi);

    g_eax=rs_word(PC_SESSION);
    uint32_t pair=g_eax+(view.second?RS_SESSION_PAIR_TWO:RS_SESSION_PAIR_ONE);
    g_ecx=rs_word(pair+4);
    g_edx=rs_word(pair);
    g_eax=local;
    RESULTSVC_INVOKE(top,view.left?0x435014:view.second?0x434f98:0x434f0e,FC_ENTRY(fc_guest_bufferformat),
                     local,RS_PAIR,g_edx,g_ecx);
    FcScorePanel box=fc_score_panel(FC_SCORE_PAIR,view.left,g_edi,0);
    if (view.left) {
        RESULTSVC_INVOKE(top,0x435026,FC_ENTRY(fc_guest_meterpanel),g_ebp,box.x,box.y,box.width,box.height,g_ebp);
        FcScoreText text=fc_score_text(FC_SCORE_PAIR,1,g_edi);
        g_ecx=local;
        MEM32(top-4)=fc_score_ink(view.second,0);
        MEM32(top-8)=text.y;
        MEM32(top-12)=text.x;
        MEM32(top-16)=local;
        return RS_DRAW_PAIR;
    }
    g_ecx=box.x;
    RESULTSVC_INVOKE(top,view.second?0x434fb2:0x434f28,FC_ENTRY(fc_guest_meterpanel),
                     1,g_ecx,box.y,box.width,box.height,1);
    MEM32(top-4)=fc_score_ink(view.second,0);
    return RS_RIGHT_PAIR;
}

/* The session is read even when the opponent will be hidden. A split
   return leaves the split byte in AL. A negative role returns the role.
   A failed option check leaves different registers live for each slot. */
static int rs_opposing_score(void) {
    uint32_t count=rs_word(PC_PLAYER_COUNT);
    g_edx=count;
    g_ecx=rs_word(PC_SESSION);
    uint8_t split=0;
    int32_t side=0;
    if (count!=1) {
        g_eax=rs_al(g_eax,rs_byte(RS_SPLIT));
        split=(uint8_t)g_eax;
        if (!split) {
            g_eax=rs_word(RS_SIDE);
            side=(int32_t)g_eax;
        }
    }
    enum FcScoreOpponent other=fc_score_opponent(count,split,side);
    if (other==FC_SCORE_HIDDEN) return 0;
    if (other==FC_SCORE_SHARED) {
        g_eax=rs_word(g_ebx+PC_ACTOR_PLAYER);
        g_eax=rs_al(g_eax,rs_byte(g_eax+PC_PLAYER_INDEX));
        switch (fc_score_option((uint8_t)g_eax)) {
        case FC_SCORE_NEITHER:
            return 0;
        case FC_SCORE_OPTION_ONE:
            g_esi=rs_word(g_ecx+PC_SESSION_OPTION_ONE);
            if (!fc_score_enabled((int32_t)g_esi)) return 0;
            break;
        case FC_SCORE_OPTION_TWO:
            g_eax=rs_word(g_ecx+PC_SESSION_OPTION_TWO);
            if (!fc_score_enabled((int32_t)g_eax)) return 0;
            break;
        }
    }
    player_sub(g_edx,1);
    uint8_t slot=0;
    if (other==FC_SCORE_SHARED) {
        g_edx=rs_word(g_ebx+PC_ACTOR_PLAYER);
        g_eax=rs_al(g_eax,rs_byte(g_edx+PC_PLAYER_INDEX));
        rs_test8(g_eax);
        slot=(uint8_t)g_eax;
    }
    int second=fc_score_other_second(count,slot);
    g_esi=rs_word(g_ecx+(second?PC_SESSION_CPU_POINTS:PC_SESSION_POINTS));
    return 1;
}

static void rs_opposing_style(uint32_t top) {
    uint32_t local=top+RS_HUD_TEXT;
    g_eax=rs_word(PC_PLAYER_COUNT);
    g_ecx=1;
    /* In multiplayer write the first ink before reading the slot. Keep
       this word live across both panel draws, even on a flashing line. */
    uint8_t slot=0;
    if (g_eax!=1) {
        g_edx=rs_word(g_ebx+PC_ACTOR_PLAYER);
        MEM32(top+RS_ACTOR_OR_INK)=FC_SCORE_FIRST_INK;
        slot=rs_byte(g_edx+PC_PLAYER_INDEX);
    }
    if (fc_score_other_second(g_eax,slot)) MEM32(top+RS_ACTOR_OR_INK)=FC_SCORE_SECOND_INK;

    uint32_t extra=fc_score_extra((int32_t)g_esi);
    FcScorePanel points=fc_score_panel(FC_SCORE_OTHER_POINTS,0,g_edi,extra);
    player_sub(g_edi,extra);
    g_esi=points.offset;
    g_eax=points.width;
    g_edx=points.x;
    RESULTSVC_INVOKE(top,0x435148,FC_ENTRY(fc_guest_meterpanel),g_ecx,g_edx,points.y,g_eax,points.height,g_ecx);
    uint32_t ink=g_ebp?FC_SCORE_FLASH_INK:MEM32(top+RS_ACTOR_OR_INK);
    FcScoreText label=fc_score_text(FC_SCORE_OTHER_POINTS,0,g_esi);
    player_add(g_esi,FC_SCORE_POINTS_X);
    g_esi=label.x;
    g_eax=local;
    RESULTSVC_INVOKE(top,0x43516c,FC_ENTRY(fc_guest_textdraw),local,g_esi,label.y,ink);

    /* The number formatting below uses a fresh player and session. */
    uint32_t count=rs_word(PC_PLAYER_COUNT);
    g_eax=count;
    g_esi=1;
    player_sub(g_eax,g_esi);
    slot=0;
    if (count!=1) {
        g_ecx=rs_word(g_ebx+PC_ACTOR_PLAYER);
        g_eax=rs_al(g_eax,rs_byte(g_ecx+PC_PLAYER_INDEX));
        rs_test8(g_eax);
        slot=(uint8_t)g_eax;
    }
    int second=fc_score_other_second(count,slot);
    uint32_t pair=rs_word(PC_SESSION)+(second?RS_SESSION_PAIR_TWO:RS_SESSION_PAIR_ONE);
    g_edx=rs_word(pair+4);
    g_eax=rs_word(pair);
    MEM32(top-4)=g_edx;
}

static void rs_opposing_pair(uint32_t top) {
    /* At 4351ac the caller has already pushed the second number. */
    g_ecx=top+RS_HUD_TEXT;
    MEM32(top-8)=g_eax;
    MEM32(top-12)=RS_PAIR;
    MEM32(top-16)=g_ecx;
    resultsvc_call(0x4351b7,FC_ENTRY(fc_guest_bufferformat),top-20,4);
    FcScorePanel box=fc_score_panel(FC_SCORE_OTHER_PAIR,0,g_edi,0);
    g_edx=box.x;
    RESULTSVC_INVOKE(top,0x4351cf,FC_ENTRY(fc_guest_meterpanel),g_esi,g_edx,box.y,box.width,box.height,g_esi);
    g_eax=MEM32(top+RS_ACTOR_OR_INK);
    FcScoreText text=fc_score_text(FC_SCORE_OTHER_PAIR,0,g_edi);
    player_add(g_edi,FC_SCORE_PAIR_X);
    g_edi=text.x;
    g_ecx=top+RS_HUD_TEXT;
    RESULTSVC_INVOKE(top,0x4351ea,FC_ENTRY(fc_guest_textdraw),g_ecx,g_edi,text.y,g_eax);
}

static int rs_opposing_health(uint32_t top) {
    FcMeterColour colour;
    g_eax=rs_word(PC_PLAYER_COUNT);
    player_sub(g_eax,g_esi);
    if (g_eax==g_esi) {
        /* Single-player adds the captain's level and skips the bar
           completely after the captain is defeated. */
        g_edx=rs_word(PC_SESSION);
        g_ecx=top+16;
        uint32_t level=rs_word(g_edx+PC_SESSION_LEVEL);
        player_flags(FK_INC,level,1,0);
        g_eax=level+1;
        RESULTSVC_INVOKE(top,0x435214,FC_ENTRY(fc_guest_bufferformat),g_ecx,RS_LEVEL,g_eax);
        g_edx=top+16;
        RESULTSVC_INVOKE(top,0x43522d,FC_ENTRY(fc_guest_textdraw),g_edx,286,228,8);
        g_edi=rs_word(PC_CAPTAIN_ACTOR);
        g_eax=rs_low(g_eax,rs_half(g_edi+PC_ACTOR_HEALTH));
        if ((int16_t)g_eax<=0) return 0;
        uint32_t current=(uint16_t)g_eax;
        g_esi=rs_i16(g_edi+PC_ACTOR_MAX_HEALTH);
        colour=fc_meter_colour((int32_t)current,(int32_t)g_esi,0);
        g_edx=rs_word(g_edi+0x134);
        g_ebx=fc_opposing_warning(current,g_esi);
        g_ecx=colour.red;
        g_eax=rs_word(g_edx+0xa4);
        g_eax*=rs_word(g_edx+0xa8);
    } else {
        uint32_t data=rs_word(g_ebx+PC_ACTOR_PLAYER);
        uint32_t peer=rs_i8(data+PC_PLAYER_INDEX)^g_esi;
        g_ecx=rs_word(PC_PLAYER_ACTORS+4*peer);
        g_esi=rs_i16(g_ecx+PC_ACTOR_HEALTH);
        g_edi=rs_i16(g_ecx+PC_ACTOR_MAX_HEALTH);
        g_ecx=rs_word(g_ecx+PC_ACTOR_PLAYER);
        colour=fc_meter_colour((int32_t)g_esi,(int32_t)g_edi,0);
        g_ebx=fc_opposing_warning(g_esi,g_edi);
        g_edx=colour.red;
        uint32_t meter=pc_player_meter(g_ecx,0);
        g_eax=rs_word(meter+PC_METER_CURRENT);
        g_eax*=rs_word(meter+PC_METER_SCALE);
    }
    MEM32(top-4)=g_ebx;
    MEM32(top-8)=colour.blue;
    MEM32(top-12)=colour.green;
    MEM32(top-16)=colour.red;
    return 1;
}

static void rs_opposing_meter(uint32_t top) {
    /* The common continuation at 435301 borrows all four colour and
       warning arguments. Its signed low byte is deliberately unclamped. */
    FcMeterFill fill=fc_meter_fill(g_eax,0);
    g_eax=fill.rounded;
    player_shift(g_eax,fill.carry);
    g_ecx=(uint32_t)fill.extent;
    MEM32(top-20)=g_ecx;
    MEM32(top-24)=218;
    MEM32(top-28)=307;
    resultsvc_call(0x435317,FC_ENTRY(fc_guest_meterbar),top-32,7);
}

static void rs_hud_scores(uint32_t top,HudStage start) {
    if (start==RS_FIRST_POINTS) start=rs_primary_score(top);
    if (start==RS_RIGHT_PAIR) {
        /* At 434fbc the pair ink is already at top-4. At 435039 all
           four draw arguments are live, including the text pointer. */
        FcScoreText text=fc_score_text(FC_SCORE_PAIR,0,g_edi);
        g_edx=text.x;
        g_eax=top+RS_HUD_TEXT;
        MEM32(top-8)=text.y;
        MEM32(top-12)=g_edx;
        MEM32(top-16)=g_eax;
    }
    if (start<=RS_DRAW_PAIR) {
        resultsvc_call(0x435039,FC_ENTRY(fc_guest_textdraw),top-20,4);
        if (!rs_opposing_score()) return;
    }
    if (start<=RS_OTHER_POINTS) {
        g_eax=top+RS_HUD_TEXT;
        RESULTSVC_INVOKE(top,0x4350c1,FC_ENTRY(fc_guest_bufferformat),g_eax,RS_POINTS,g_esi);
        g_ebp=rs_score_flash(g_esi);
    }
    if (start<=RS_OTHER_STYLE) rs_opposing_style(top);
    if (start<=RS_OTHER_PAIR) {
        rs_opposing_pair(top);
        if (!rs_opposing_health(top)) return;
    }
    rs_opposing_meter(top);
}

static void rs_hud_end(uint32_t top) {
    rs_side(0);
    rs_restore(top+16);
    player_add(top+16,32);
    g_esp=top+52;
}

void fc_guest_gameplayhud(void) {
    uint32_t sp=g_esp,top=sp-48;
    g_eax=rs_word(PC_PHASE);
    rs_save(sp-32);
    player_sub(g_eax,4);
    if (g_eax==4) {
        g_ebx=MEM32(sp+4);
        RESULTSVC_INVOKE(top,0x434caa,FC_ENTRY(fc_guest_reticle),g_ebx);
        rs_side(-1);
        RESULTSVC_INVOKE(top,0x434cb3,FC_ENTRY(fc_guest_hudcounters),g_ebx);
        rs_health(top);
        g_eax=g_ebx+0xa0;
        g_ecx=g_ebx+0x50;
        if (rs_second_view()) rs_side(1);
        RESULTSVC_INVOKE(top,0x434d67,FC_ENTRY(fc_guest_radarframe),g_ebx,g_ecx,g_eax);
        RESULTSVC_INVOKE(top,0x434d70,FC_ENTRY(fc_guest_mapmarks),g_ebx);
        rs_hud_notice(top);
        rs_side(0);
        rs_divider(top);
        g_eax=rs_word(PC_SESSION);
        uint32_t kind=rs_word(g_eax+PC_SESSION_MODE);
        player_sub(kind,1);
        if (kind==1) {
            rs_side(rs_second_view()?-1:1);
            rs_hud_scores(top,RS_FIRST_POINTS);
        }
    }
    rs_hud_end(top);
}

static void rs_hud_resume(uint32_t top,HudStage start) {
    rs_hud_scores(top,start);
    rs_hud_end(top);
}
void fc_guest_resume_gameplayhud_0(void) { rs_hud_resume(g_esp+4,RS_RIGHT_PAIR); }
void fc_guest_resume_gameplayhud_1(void) { rs_hud_resume(g_esp+16,RS_DRAW_PAIR); }
void fc_guest_resume_gameplayhud_2(void) { rs_hud_resume(g_esp,RS_OTHER_POINTS); }
void fc_guest_resume_gameplayhud_3(void) { rs_hud_resume(g_esp,RS_OTHER_STYLE); }
void fc_guest_resume_gameplayhud_4(void) { rs_hud_resume(g_esp+4,RS_OTHER_PAIR); }
void fc_guest_resume_gameplayhud_5(void) { rs_hud_resume(g_esp+16,RS_OTHER_METER); }
