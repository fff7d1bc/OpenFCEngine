/* Exercise both packet producers' shared rules with a scripted reader.
   No game image, tables, stack or graphics context. */
#include "rendering/view/rewrite_terrain_packet.h"
#include <assert.h>

typedef struct { uint32_t address,value; int width; } Transfer;
static Transfer expected[16];
static unsigned count,cursor;

/* Positive widths are loads. Stores must reach the consumer at the
   right width even when only the low byte of a word is visible. */
static void expect(int width,uint32_t address,uint32_t value) {
    assert(count<sizeof expected/sizeof *expected);
    expected[count++]=(Transfer){address,value,width};
}
static uint32_t fetch(uint32_t address,unsigned width) {
    assert(cursor<count);
    Transfer t=expected[cursor++];
    assert(t.width==(int)width && t.address==address);
    return t.value;
}
static void store(uint32_t address,uint32_t value,unsigned width) {
    assert(cursor<count);
    Transfer t=expected[cursor++];
    assert(t.width==-(int)width && t.address==address);
    assert(t.value==(width==1?(uint8_t)value:width==2?(uint16_t)value:value));
}
static void complete(void) {
    assert(cursor==count);
    cursor=count=0;
}

static const FcTerrainFields io={fetch,store};

static void materials(void) {
    const uint8_t command[]={0xa3,0xa4,0xc3,0xc4,0xd3,0xd4,0xc3,0xc4};
    for (unsigned word=0;word<65536;word++) {
        unsigned scale=word>=32768?8:4;
        FcTerrainColor c=fc_terrain_color((uint16_t)word);
        assert(c.mask==31*scale && (1u<<c.shift)==scale);
        assert(c.green==word*scale/32);
        assert(c.r==((word/1024)%32)*scale);
        assert(c.g==((word/32)%32)*scale);
        assert(c.b==(word%32)*scale);

        expect(4,0x50dc20+4*((word/256)%8),0x1a980);
        assert(fc_terrain_sheet(&io,word)==0x1a980);
        complete();
        /* Resume a common style label with each possible shape bit,
           regardless of the one that would enter from a fresh face. */
        for (unsigned label=0;label<8;label++) for (unsigned quad=0;quad<2;quad++) {
            FcTerrainStyle s=fc_terrain_style(word,label,0xfffffffeu+quad);
            unsigned index=label>=6?label:2*(label/2)+quad;
            assert(s.command==command[index]+((word&4096)?8:0));
            assert(s.palette_offset==((label==4 || label==5)?16384u:0));
        }
    }
    for (unsigned style=0;style<8;style++) {
        expect(-1,104,command[style]+8);
        expect(4,348,0xfffff000u);
        expect(-4,116,style==4 || style==5?0x3000u:0xfffff000u);
        fc_terrain_bind(&io,100,300,fc_terrain_style(4096,style,style));
        complete();
    }
}

static void coordinates(void) {
    for (unsigned face=0;face<1024;face++) for (unsigned uv=0;uv<1024;uv++) {
        uint32_t word=(face<<22)|(uv<<1)|0x003ff801;
        expect(4,84,0xffffff00u);
        expect(4,88,0x1000);
        FcTerrainFace found=fc_terrain_face(&io,80,word);
        assert(found.material==0xffffff00u+2*face && found.uv==0x1000+2*uv);
        complete();
    }

    /* Source is one pair behind scratch. Each next read aliases the
       previous write. The first addition carries between bytes and wraps. */
    uint32_t scratch=0x4a3198;
    assert(fc_terrain_uv(&io,scratch-2,0xf7ff)==scratch-2);
    expect(2,scratch-2,0xfeff);
    expect(2,0x4a3ab8,0x102);
    for (unsigned i=0;i<4;i++) {
        if (i) expect(2,scratch-2+2*i,1+0x102*(i-1));
        expect(-2,scratch+2*i,1+0x102*i);
    }
    assert(fc_terrain_uv(&io,scratch-2,0x800)==scratch);
    complete();

    for (unsigned pairs=3;pairs<=4;pairs++) {
        for (unsigned i=0;i<pairs;i++) {
            expect(2,scratch+2*i,0x1234+i);
            expect(-2,108+2*i,0x1234+i);
        }
        /* In the quad case the pointer store overwrites the low byte
           of the descriptor. The slot must come from the second read. */
        uint32_t sheet=pairs==4?84:300;
        uint32_t slot=pairs==4?0x78:3;
        expect(4,sheet+36,0xfea70003);
        expect(-1,105,7);
        expect(4,sheet+40,0x12345678);
        expect(-4,120,0x12345678);
        expect(1,sheet+36,slot);
        expect(-1,107,slot);
        assert(fc_terrain_texture(&io,100,sheet,scratch,pairs)==0x12345600+slot);
        complete();
    }
}

static void lighting(void) {
    enum { NW,NE,SE,SW };
    const unsigned triangle[8][3]={
        {NW,NE,SW},{NE,SE,SW},{NW,SE,SW},{NW,NE,SE},
        {NW,SE,SW},{NW,SE,SW},{NW,SE,SW},{NW,SE,SW}
    };
    for (unsigned tile=0;tile<256;tile++) {
        unsigned x=tile%16,y=tile/16,right=(x+1)%16,below=(y+1)%16;
        unsigned corners[]={tile,y*16+right,below*16+right,below*16+x};
        FcTerrainCell c=fc_terrain_cell(tile);
        for (unsigned shape=0;shape<8;shape++) {
            unsigned first=fc_terrain_first(shape,tile,c);
            unsigned second=(fc_terrain_lower_middle(shape)?c.below:c.row)|c.right;
            unsigned third=fc_terrain_third(shape,c.below,c.column,c.right);
            assert(first==corners[triangle[shape][0]]);
            assert(second==corners[triangle[shape][1]]);
            assert(third==corners[triangle[shape][2]]);
        }
        for (unsigned i=0;i<4;i++) {
            expect(1,0x4a3078+corners[i],i+91);
            expect(-1,124+4*i,i+91);
        }
        fc_terrain_top(&io,100,tile,c);
        assert(cursor==4);
        assert(fc_terrain_bottom(&io,100,c)==93);
        complete();
    }

    /* All combinations of the three six-bit fields written before
       the fourth-vertex check. Vary the unused high and low bits. */
    for (unsigned n=0;n<64*64*64;n++) {
        uint32_t packed=(n<<24)|(n<<6)|(n%64);
        expect(-1,124,4*(n/4096));
        expect(-1,128,4*((n/64)%64));
        expect(-1,132,4*(n%64));
        uint32_t third=fc_terrain_levels(&io,100,packed);
        assert((third&255)==4*(n%64) && third/256==packed/16384);
        complete();
    }
}

int main(void) {
    materials();
    coordinates();
    lighting();
    return 0;
}
