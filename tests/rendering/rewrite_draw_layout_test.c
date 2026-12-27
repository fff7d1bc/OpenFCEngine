/* Independent representation of a guest draw command. The real engine
   reads partial fields and cannot alias a live buffer through this type. */
#include <assert.h>
#include <stddef.h>
#include "rendering/rewrite_draw_layout.h"

typedef struct {
    uint32_t first;
    uint8_t command,format,blend,slot;
    uint8_t uv[4][2];
    uint32_t palette,pixels;
    uint8_t colour[4][4];
    int16_t xy[4][2];
} FixturePacket;

int main(void) {
    assert(FC_DRAW_RECORDS==0x499b0c && FC_DRAW_CURSOR==0x511dc0);
    assert(FC_DRAW_PACKET_BYTES==56 && sizeof(FixturePacket)==FC_DRAW_PACKET_BYTES);
    assert(offsetof(FixturePacket,command)==FC_DRAW_COMMAND);
    assert(offsetof(FixturePacket,format)==FC_DRAW_FORMAT);
    assert(offsetof(FixturePacket,blend)==FC_DRAW_BLEND);
    assert(offsetof(FixturePacket,slot)==FC_DRAW_SLOT);
    assert(offsetof(FixturePacket,uv)==FC_DRAW_UV);
    assert(offsetof(FixturePacket,palette)==FC_DRAW_PALETTE);
    assert(offsetof(FixturePacket,pixels)==FC_DRAW_PIXELS);
    assert(offsetof(FixturePacket,colour)==FC_DRAW_COLOUR);
    assert(offsetof(FixturePacket,xy)==FC_DRAW_XY);
    for (unsigned i=0;i<32;i++)
        assert(fc_draw_sheet_slot(i)==0x50dc20u+4*i);
    assert(fc_draw_sheet_slot(UINT32_MAX)==0x50dc1c);
    assert(fc_draw_sheet_slot(0x40000000)==0x50dc20);
    const uint32_t bases[]={0,7,0x5102d0,0x7fffffffu,0xfffffff0u,UINT32_MAX};
    for (unsigned i=0;i<sizeof bases/sizeof *bases;i++) {
        uint32_t p=bases[i];
        for (unsigned j=0;j<4;j++) {
            assert(fc_draw_uv(p,j)==p+8+2*j);
            assert(fc_draw_colour(p,j)==p+24+4*j);
            assert(fc_draw_x(p,j)==p+40+4*j);
            assert(fc_draw_y(p,j)==p+42+4*j);
        }
        assert(fc_draw_y(p,3)+2==p+FC_DRAW_PACKET_BYTES);
    }
    return 0;
}
