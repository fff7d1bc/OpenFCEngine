/* Panel coordinates use logical pixels. Icon positions use half pixels,
   and the four vertices of a gradient are in quarter pixels. */
#include "hud_internal.h"
#include "native_hudsvc.h"

void fc_draw_panel(uint32_t colour,uint32_t x,uint32_t y,uint32_t width,uint32_t height,int translucent) {
    uint32_t packet=fc_hud_packet();
    fc_set_u32(packet,0);
    fc_set_u8(packet+FC_DRAW_BLEND,1);
    fc_set_u8(packet+FC_DRAW_COMMAND,translucent?0x3d:0x35);
    fc_set_u8(packet+FC_DRAW_COLOUR+1,(colour>>8)&124);
    fc_set_u8(packet+FC_DRAW_COLOUR+2,(colour>>3)&124);
    fc_set_u8(packet+FC_DRAW_COLOUR+3,(colour&31)*4);
    fc_set_u16(fc_draw_x(packet,0),x);
    fc_set_u16(fc_draw_y(packet,0),y);
    fc_set_u16(fc_draw_x(packet,1),width);
    fc_set_u16(fc_draw_y(packet,1),height);
}

void fc_meter_icon(uint32_t icon,int flash,uint32_t x,uint32_t y) {
    uint32_t u=icon*34+35,packet=fc_hud_packet();
    fc_set_u32(packet,0);
    uint32_t sheet=fc_get_u32(fc_draw_sheet_slot(10));
    fc_set_u8(packet+FC_DRAW_COMMAND,0xbc);
    fc_set_u8(packet+FC_DRAW_BLEND,1);
    int blink=flash && (fc_get_u8(PC_MISSION_CLOCK)&0x40);
    fc_set_u8(packet+FC_DRAW_COLOUR+1,blink?0xc0:0x60);
    fc_set_u8(packet+FC_DRAW_COLOUR+2,blink?0xa0:0x60);
    fc_set_u8(packet+FC_DRAW_COLOUR+3,blink?0xa0:0x60);
    for (unsigned i=0;i<4;i++) {
        unsigned right=i==1 || i==2;
        fc_set_u16(fc_draw_x(packet,i),8*x+128*right);
        fc_set_u16(fc_draw_y(packet,i),8*y-(i<2?128:0));
        fc_set_u8(fc_draw_uv(packet,i),u+32*right);
        fc_set_u8(fc_draw_uv(packet,i)+1,i<2?1:33);
    }
    fc_set_u32(packet+FC_DRAW_PALETTE,fc_get_u32(sheet+48)+0x4000);
    fc_set_u8(packet+FC_DRAW_FORMAT,(fc_get_u32(sheet+36)>>16)&15);
    fc_set_u32(packet+FC_DRAW_PIXELS,fc_get_u32(sheet+40));
    fc_set_u8(packet+FC_DRAW_SLOT,10);
}

static void gradient(uint32_t x,uint32_t top,uint32_t bottom,
                     FcHudChannel r,FcHudChannel g,FcHudChannel b) {
    /* The two middle edges share a bright colour. */
    for (unsigned side=0;side<2;side++) {
        uint32_t packet=fc_hud_packet();
        fc_set_u32(packet,0);
        fc_set_u8(packet+FC_DRAW_COMMAND,0x5c);
        fc_set_u8(packet+FC_DRAW_BLEND,1);
        for (unsigned i=0;i<4;i++) {
            unsigned column=side+(i==1 || i==2);
            uint32_t colour=fc_draw_colour(packet,i);
            fc_set_u16(fc_draw_x(packet,i),x+32*column);
            fc_set_u16(fc_draw_y(packet,i),i<2?top:bottom);
            fc_set_u8(colour+1,column==1?r.bright:r.shade);
            fc_set_u8(colour+2,column==1?g.bright:g.shade);
            fc_set_u8(colour+3,column==1?b.bright:b.shade);
        }
    }
}

void fc_meter_bar(uint32_t x,uint32_t y,uint32_t height,
                  uint32_t red,uint32_t green,uint32_t blue,int flash) {
    fc_draw_panel(0x2000,2*x,2*y-96,16,96,1);
    int dim=flash && (fc_get_u32(PC_MISSION_CLOCK)&128);
    gradient(8*x,8*y-4*height,8*y,fc_hud_channel(red,dim),
             fc_hud_channel(green,dim),fc_hud_channel(blue,dim));
    fc_draw_panel(0x7fff,2*x+4,2*y-96,8,2,0);
    fc_draw_panel(0x7fff,2*x+4,2*y-48,8,2,0);
    fc_draw_panel(0x7fff,2*x+4,2*y-2,8,2,0);
    fc_draw_panel(0x7fff,2*x+6,2*y-72,4,2,0);
    fc_draw_panel(0x7fff,2*x+6,2*y-24,4,2,0);
}
