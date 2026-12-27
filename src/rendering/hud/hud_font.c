/* HUD fonts have a 28-byte header and a byte index for each code.
   Width is measured at the authored size and scaled once. Drawing
   scales the origin only, then uses the glyphs' native advances. */
#include "hud_internal.h"
#include "native_hudsvc.h"
#include "native_score.h"
#include "rewrite_radio_layout.h"
#include "platform/rewrite_display_layout.h"

enum {
    HUD_INKS=0x48b2b0, HUD_PALETTES=0x4a1d50,
    HUD_FONT_INDEX=0x4a1fd0, HUD_FONTS=0x4a1fd8, HUD_FONT=0x4a28b8,
    HUD_COLOUR_COUNT=0x4a28bc, HUD_FONT_COUNT=0x4a28c0,
    HUD_FONT_BYTES=284, HUD_GLYPH_BYTES=11, HUD_FONT_LIMIT=8
};

void fc_reset_hud(void) {
    static const uint8_t colours[FC_HUD_PALETTE_LIMIT][3]={
        {0,0,0},{31,10,10},{10,31,10},{10,10,31},
        {16,16,16},{31,0,0},{0,31,0},{0,0,31},
        {31,31,31},{31,31,0},{31,0,31},{0,31,31},
        {24,16,0},{20,0,20},{0,20,20},{19,25,25},
        {11,23,31},{31,31,31},{31,31,31},{31,31,31}
    };
    fc_set_u32(PC_RADIO_FRAME,0);
    fc_set_u32(HUD_FONT,0);
    fc_set_u32(HUD_COLOUR_COUNT,0);
    fc_set_u32(HUD_FONT_COUNT,0);
    fc_set_u32(PC_PENDING_SOUND,0);
    for (unsigned i=0;i<FC_HUD_PALETTE_LIMIT;i++) {
        const uint8_t *colour=colours[i];
        uint16_t palette[FC_HUD_PALETTE_SIZE];
        fc_hud_palette(palette,colour[0],colour[1],colour[2],fc_get_u8(PC_DISPLAY_RGB565)!=0);
        memcpy(fc_game_pointer(HUD_PALETTES+i*sizeof palette),palette,sizeof palette);
        fc_set_u32(HUD_COLOUR_COUNT,i+1);
    }
}

static void select_font(uint32_t index) {
    if ((int32_t)index>=(int32_t)fc_get_u32(HUD_FONT_COUNT)) return;
    fc_set_u32(HUD_FONT_INDEX,index);
    fc_set_u32(HUD_FONT,HUD_FONTS+HUD_FONT_BYTES*index);
}

void fc_select_hud_font(void) {
    static const uint8_t slots[]={0,0,1,1,2,3,4,5,5,6,6};
    uint32_t mode=fc_get_u32(PC_DISPLAY_REQUEST);
    select_font(mode<sizeof slots?slots[mode]:2);
}

static uint32_t image_depth(uint32_t image) {
    return fc_get_u8(image)==0x44?1:4;
}

void fc_register_font(uint32_t resource) {
    uint32_t count=fc_get_u32(HUD_FONT_COUNT);
    if ((int32_t)count>=HUD_FONT_LIMIT) return;
    uint32_t font=HUD_FONTS+HUD_FONT_BYTES*count,data=fc_get_u32(resource);
    uint32_t image=data+fc_get_u32(data+28);
    fc_set_u32(font+24,resource);
    fc_set_u16(font+2,fc_hud_i8(data+18));
    fc_set_u16(font+4,fc_hud_i8(data+19));
    fc_set_u16(font+6,0);
    uint16_t length=fc_get_u16(data+10);
    fc_set_u32(font+20,image);
    fc_set_u16(font+12,length);
    uint32_t glyph=data+fc_get_u32(data+20);
    fc_set_u32(font+16,glyph);
    fc_set_u16(font+8,0);
    fc_set_u16(font+10,0);
    /* Duplicate character codes select their last record. */
    for (int32_t i=0;i<(int16_t)fc_get_u16(font+12);i++,glyph+=HUD_GLYPH_BYTES) {
        fc_set_u8(font+28+fc_get_u8(glyph),i);
        fc_set_u16(font+10,fc_get_u16(font+10)+fc_get_u8(glyph+2));
        int32_t width=fc_get_u8(glyph+2),height=fc_get_u8(glyph+3);
        if (width>(int16_t)fc_get_u16(font+8)) fc_set_u16(font+8,width);
        if (height>(int16_t)fc_get_u16(font+6)) fc_set_u16(font+6,height);
    }
    int32_t sum=(int16_t)fc_get_u16(font+10),divisor=(int16_t)fc_get_u16(font+12);
    fc_set_u16(font+10,divisor?sum/divisor:0);
    fc_set_u16(font,image_depth(image));
    uint32_t row=image_depth(image)*fc_hud_i16(image+4);
    fc_set_u16(font+14,(uint32_t)((int32_t)(row+31)>>3)&~3u);
    count=fc_get_u32(HUD_FONT_COUNT)+1;
    fc_set_u32(HUD_FONT_COUNT,count);
    if (count==1) select_font(0);
}

static uint32_t glyph_record(uint32_t font,uint8_t code) {
    uint32_t index=fc_get_u8(font+28+code);
    return fc_get_u32(font+16)+HUD_GLYPH_BYTES*index;
}

uint32_t fc_text_width(const char *text) {
    uint32_t font=fc_get_u32(HUD_FONT),width=0;
    if (font) {
        for (;*text;text++)
            if ((int8_t)*text>=32) width+=fc_hud_i8(glyph_record(font,*text)+8);
    }
    return fc_hud_width(width,fc_get_u32(PC_DISPLAY_REQUEST));
}

static uint32_t glyph_draw(uint8_t code,uint32_t x,uint32_t y,uint16_t ink) {
    uint32_t packet=fc_hud_packet();
    fc_set_u32(packet,0);
    uint32_t glyph=glyph_record(fc_get_u32(HUD_FONT),code);
    fc_set_u8(packet+FC_DRAW_COMMAND,0x8e);
    fc_set_u8(packet+FC_DRAW_BLEND,1);
    fc_set_u16(fc_draw_x(packet,0),x+fc_hud_i8(glyph+9));
    fc_set_u16(fc_draw_y(packet,0),y+fc_hud_i8(glyph+10));
    static const uint8_t crop[4]={4,6,2,3};
    for (unsigned i=0;i<4;i++) fc_set_u8(packet+FC_DRAW_UV+i,fc_get_u8(glyph+crop[i]));
    fc_set_u8(packet+FC_DRAW_FORMAT,fc_get_u8(fc_get_u32(HUD_FONT))-1);
    uint32_t image=fc_get_u32(fc_get_u32(HUD_FONT)+20);
    fc_set_u8(packet+FC_DRAW_SLOT,13);
    fc_set_u32(packet+FC_DRAW_PIXELS,image+16);
    fc_set_u32(packet+FC_DRAW_PALETTE,HUD_PALETTES+32*ink);
    fc_set_u16(packet+FC_DRAW_COLOUR+2,fc_get_u16(HUD_INKS+2*ink));
    return fc_hud_i8(glyph+8);
}

void fc_draw_text(const char *text,uint32_t x,uint32_t y,uint16_t ink) {
    if (!fc_get_u32(HUD_FONT)) return;
    uint32_t mode=fc_get_u32(PC_DISPLAY_REQUEST);
    x=fc_hud_origin(x,mode,0);
    y=fc_hud_origin(y,mode,1);
    for (;*text;text++) {
        uint8_t code=*text;
        if (code>=10 && code<32) ink=code-10;
        else x+=glyph_draw(code,x,y,ink);
    }
}

void fc_draw_number(uint32_t value,uint32_t x,uint32_t y,uint16_t ink) {
    char text[32];
    fc_score_number(text,(int32_t)value);
    fc_draw_text(text,x,y,ink);
}
