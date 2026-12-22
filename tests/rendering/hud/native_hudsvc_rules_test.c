/* Rules independent of the PC dispatch table and asset memory. */
#include "rendering/hud/native_hudsvc.h"
#include <assert.h>

static void palette_modes(void) {
    uint16_t a[FC_HUD_PALETTE_SIZE],b[FC_HUD_PALETTE_SIZE];
    fc_hud_palette(a,31,31,31,0);
    fc_hud_palette(b,31,31,31,1);
    assert(!a[0] && !b[0]);
    assert(a[15]==0x7fff && b[15]==0xffdf);
    for (unsigned i=1;i<16;i++) {
        assert(!!(a[i]&0x8000)==(i<=6));
        assert(!!(b[i]&0x20)==(i<=6));
    }
    fc_hud_palette(a,0x100,0x200,0x300,0);
    assert(a[6]==0x8000 && !a[7] && !a[15]);
}

static void text_modes(void) {
    const int32_t x[]={-37,-47,-56,-59,-74,-93,-111,-118,-129,-148,-186};
    const int32_t y[]={-37,-47,-56,-59,-74,-89,-105,-112,-122,-140,-176};
    const int32_t advance[]={-74,-59,-49,-46,-37,-30,-25,-23,-21,-19,-14};
    for (unsigned i=0;i<11;i++) {
        assert((int32_t)fc_hud_origin(-37,i,0)==x[i]);
        assert((int32_t)fc_hud_origin(-37,i,1)==y[i]);
        assert((int32_t)fc_hud_width(-37,i)==advance[i]);
    }
    assert(fc_hud_width(37,9)==18);
    assert(fc_hud_width(37,99)==37);
    assert(fc_hud_origin(0x70001234,7,1)==14918);
    assert(fc_hud_width(0x70001234,1)==7456);
    assert((int32_t)fc_hud_width(0x70001234,8)==-153389026);
    assert((int32_t)fc_hud_width(0x70001234,10)==-107372318);
}

static void meter_and_markers(void) {
    FcHudChannel a=fc_hud_channel(31,0),b=fc_hud_channel(31,1),c=fc_hud_channel(-31,1);
    assert(a.bright==31 && a.shade==7);
    assert(b.bright==15 && b.shade==3);
    assert((int32_t)c.bright==-15 && (int32_t)c.shade==-3);
    assert(!fc_hud_show_bearing(8192,-8192));
    assert(fc_hud_show_bearing(8193,0) && fc_hud_show_bearing(0,-8193));
    assert(fc_hud_radar_center(1,1)==0x820000);
    assert(fc_hud_radar_center(1,0)==0x1e0000);
    assert(fc_hud_radar_center(0,1)==0x1e0000);
    for (unsigned i=0;i<256;i++) {
        assert(fc_hud_mark_visible(i,0)==((i&31)<23));
        assert(fc_hud_mark_visible(i,128));
    }
    assert((int32_t)fc_hud_plot_axis(-1)==-1);
    assert(fc_hud_plot_axis(8192)==3);
}

static void reticle(void) {
    for (int i=INT16_MIN;i<=INT16_MAX;i++) {
        /* Signed quarter-pixel coordinates round toward negative infinity. */
        int rounded=(i<0?i-3:i)/4;
        assert((int32_t)fc_hud_target_corner(i)==rounded-16);
        FcSightDepth depth=fc_hud_sight_depth(i,INT16_MAX);
        assert(depth.key==(uint32_t)(i<1024?1024:i));
        assert((int32_t)depth.relative==i-1024);
        depth=fc_hud_sight_depth(INT16_MAX,i);
        assert(depth.key==(uint32_t)(i<1024?1024:i));
        assert((int32_t)depth.relative==i-1024);
    }
    assert(fc_hud_sight_axis(0,1)==UINT32_MAX);
    assert(fc_hud_sight_axis(0,17)==UINT32_MAX-1);
    assert(fc_hud_sight_axis(15,UINT32_MAX)==1);
    assert(fc_hud_sight_axis(0x80000000u,1)==0x07ffffffu);
    assert(fc_hud_sight_axis(0x7fffffffu,UINT32_MAX)==0xf8000000u);
}

int main(void) {
    palette_modes();
    text_modes();
    meter_and_markers();
    reticle();
    return 0;
}
