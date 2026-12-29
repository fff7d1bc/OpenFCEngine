/* Exercise the full terrain light selection without game data or a renderer. */
#include "platform/records.h"
#include "rendering/effects/animation_channels.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/view/rewrite_terrain_packet.h"
void fc_terrain_section_effects(uint32_t section);
#include <assert.h>
#include <stdlib.h>

enum { SECTION=0x500000 };
static uint8_t lights[65536],world[65536],globals[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [0x4a]={lights,sizeof lights},[0x50]={world,sizeof world},[0x51]={globals,sizeof globals}
};

/* A triangular wave and floor division give an independent reference.
   The signed 32-bit accumulator wraps before division, even at shift 31. */
static uint8_t brightness(int folded,unsigned base,unsigned shift) {
    int64_t unit=INT64_C(1)<<(shift%32);
    int64_t sum=(uint32_t)(base*unit+folded);
    if (sum>INT32_MAX) sum-=INT64_C(1)<<32;
    return (uint8_t)(sum/unit-(sum%unit<0));
}

int main(void) {
    const uint8_t bases[]={0,1,127,128,254,255};
    const uint8_t wrapped[]={32,63,64,127,128,255};
    for (unsigned i=0;i<PC_GRID_SAMPLE_COUNT;i++) fc_set_u8(PC_GRID_REMAINING+i,i);
    for (unsigned s=0;s<32+sizeof wrapped;s++) {
        unsigned shift=s<32?s:wrapped[s-32];
        for (unsigned b=0;b<sizeof bases;b++) {
            fc_set_u32(PC_LIGHT_GRIDS,0x10000000u+(bases[b]<<8)+shift);
            for (unsigned p=0;p<256;p++) {
                /* Stagger adjacent cells and cover every pair of bytes. */
                for (unsigned i=0;i<PC_GRID_SAMPLE_COUNT;i++) fc_set_u8(PC_GRID_PEAKS+i,p+83*i);
                fc_set_u8(PC_LIGHT_GRID_CURRENT,255);
                fc_terrain_section_effects(SECTION);
                assert(fc_get_u8(PC_LIGHT_GRID_CURRENT)==0);
                for (unsigned i=0;i<PC_GRID_SAMPLE_COUNT;i++) {
                    int peak=(uint8_t)(p+83*i);
                    int folded=peak-abs((int)i-peak);
                    assert(fc_get_u8(FC_TERRAIN_LIGHTS+i)==brightness(folded,bases[b],shift));
                    assert(fc_get_u8(PC_GRID_REMAINING+i)==i && fc_get_u8(PC_GRID_PEAKS+i)==peak);
                }
            }
        }
    }
}
