/* Exercise the tactical and world material writer with synthetic sheets,
   shared UV storage and all tile positions. No assets or graphics API. */
#include "rendering/view/rewrite_terrain_packet.h"
#include "platform/records.h"
#include <assert.h>

void real_tactical_material(uint32_t packet,uint32_t section,uint32_t word,uint32_t tile,
                            const uint16_t coordinates[8]);
enum {
    SECTION=0x500100, MATERIAL=0x500200, UV=0x501000,
    COLOURS=0x502000, SHEET=0x503000, PACKET=0x504000
};
static uint8_t lights[65536],world[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [0x4a]={lights,sizeof lights},[0x50]={world,sizeof world}
};

static void draw(unsigned tile,uint32_t command) {
    const uint16_t xy[8]={0,1,2,3,4,5,65535,65534};
    real_tactical_material(PACKET,SECTION,command,tile,xy);
}

static void materials(void) {
    const uint8_t commands[]={0xa3,0xa4,0xc3,0xc4,0xd3,0xd4,0xc3,0xc4};
    for (unsigned i=0;i<8;i++) {
        uint32_t image=SHEET+64*i;
        fc_set_u32(FC_DRAW_SHEETS+4*i,image);
        fc_set_u32(image+36,0xfea70000+i);
        fc_set_u32(image+40,0x12345678);
        fc_set_u32(image+48,0xfffff000u);
    }
    for (unsigned word=0;word<65536;word++) {
        fc_set_u16(MATERIAL,word);
        draw(0,0);
        unsigned kind=word>>13;
        assert(fc_get_u8(PACKET+FC_DRAW_COMMAND)==commands[kind]+((word&4096)?8:0));
        assert(fc_get_u8(PACKET+FC_DRAW_FORMAT)==7 && fc_get_u8(PACKET+FC_DRAW_SLOT)==(word/256)%8);
        assert(fc_get_u32(PACKET+FC_DRAW_PIXELS)==0x12345678);
        assert(fc_get_u32(PACKET+FC_DRAW_PALETTE)==(kind==4 || kind==5?0x3000u:0xfffff000u));
        assert(fc_get_u16(PACKET+FC_DRAW_XY+12)==65532 && fc_get_u16(PACKET+FC_DRAW_XY+14)==65528);
    }
}

static void coordinates(void) {
    for (unsigned i=0;i<1024;i++) {
        fc_set_u16(MATERIAL+2*i,(i%8)<<8);
        fc_set_u16(UV+2*i,i);
    }
    for (unsigned face=0;face<1024;face++) for (unsigned uv=0;uv<1024;uv++) {
        draw(0,(face<<22)|(uv<<1)|0x003ff801);
        assert(fc_get_u8(PACKET+FC_DRAW_SLOT)==face%8 && fc_get_u16(PACKET+FC_DRAW_UV)==uv);
    }
    /* Every read after the first aliases the previous write. */
    fc_set_u32(SECTION+8,FC_TERRAIN_UV_SCRATCH-2);
    fc_set_u16(FC_TERRAIN_UV_SCRATCH-2,0xfeff);
    fc_set_u16(FC_TERRAIN_SCROLL,0x102);
    fc_set_u16(MATERIAL,0x2800);
    draw(0,0);
    for (unsigned i=0;i<4;i++) {
        assert(fc_get_u16(FC_TERRAIN_UV_SCRATCH+2*i)==1+0x102*i);
        assert(fc_get_u16(PACKET+FC_DRAW_UV+2*i)==1+0x102*i);
    }
    /* The pixel pointer replaces the low byte of the descriptor before
       the slot read. The format still comes from the earlier value. */
    uint32_t alias=PACKET+FC_DRAW_PIXELS-36;
    fc_set_u32(SECTION+8,UV);
    fc_set_u32(FC_DRAW_SHEETS,alias);
    fc_set_u32(alias+36,0xfea70003);
    fc_set_u32(alias+40,0x12345678);
    fc_set_u16(MATERIAL,0x2000);
    draw(0,0);
    assert(fc_get_u8(PACKET+FC_DRAW_FORMAT)==7 && fc_get_u8(PACKET+FC_DRAW_SLOT)==0x78);
    fc_set_u32(FC_DRAW_SHEETS,SHEET);
}

static void lighting(void) {
    enum { NW,NE,SE,SW };
    const unsigned triangle[8][3]={
        {NW,NE,SW},{NE,SE,SW},{NW,SE,SW},{NW,NE,SE},
        {NW,SE,SW},{NW,SE,SW},{NW,SE,SW},{NW,SE,SW}
    };
    for (unsigned i=0;i<256;i++) fc_set_u8(FC_TERRAIN_LIGHTS+i,i);
    for (unsigned tile=0;tile<256;tile++) {
        unsigned x=tile%16,y=tile/16,right=(x+1)%16,below=(y+1)%16;
        unsigned corners[]={tile,y*16+right,below*16+right,below*16+x};
        for (unsigned shape=0;shape<8;shape++) {
            fc_set_u16(MATERIAL,0xc000|shape);
            draw(tile,0);
            for (unsigned i=0;i<3;i++)
                assert(fc_get_u8(fc_draw_colour(PACKET,i))==corners[triangle[shape][i]]);
        }
        fc_set_u16(MATERIAL,0xe000);
        draw(tile,0);
        for (unsigned i=0;i<4;i++) assert(fc_get_u8(fc_draw_colour(PACKET,i))==corners[i]);
    }
    /* Exercise every six-bit level of the three common corners. */
    for (unsigned n=0;n<64*64*64;n++) {
        uint32_t packed=(n<<6)|(n%64);
        fc_set_u16(MATERIAL,0x6000|(packed>>16));
        fc_set_u16(MATERIAL+2,packed);
        draw(0,0);
        for (unsigned i=0;i<4;i++)
            assert(fc_get_u8(fc_draw_colour(PACKET,i))==4*((packed>>(18-6*i))&63));
    }
}

int main(void) {
    fc_set_u32(SECTION,COLOURS);
    fc_set_u32(SECTION+4,MATERIAL);
    fc_set_u32(SECTION+8,UV);
    materials();
    coordinates();
    lighting();
    return 0;
}
