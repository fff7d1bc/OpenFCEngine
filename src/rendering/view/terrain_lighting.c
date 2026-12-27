/* Map and terrain share one selected light grid and a packed UV offset. */
#include "gameplay/rewrite_session_layout.h"
#include "terrain.h"
#include "rewrite_view_layout.h"
#include "rewrite_terrain_packet.h"
#include "rendering/effects/animation_channels.h"
#include "rendering/effects/native_lighting.h"
#include "math/native_vector.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"

static void folded_grid(uint32_t descriptor) {
    for (unsigned i=0;i<PC_GRID_SAMPLE_COUNT;i+=4) {
        FcGridSamples cells;
        memcpy(cells.remaining,fc_game_pointer(PC_GRID_REMAINING+i),4);
        memcpy(cells.peak,fc_game_pointer(PC_GRID_PEAKS+i),4);
        FcGridLevels levels=fc_grid_countdown(cells,descriptor>>8,descriptor);
        for (unsigned j=0;j<4;j++) fc_set_u8(FC_TERRAIN_LIGHTS+i+j,levels.brightness[j]);
    }
}

static void pulse_grid(uint32_t descriptor) {
    unsigned shift=8+((descriptor>>20)&15),base=(descriptor>>8)&255;
    uint32_t step=256u<<((descriptor>>16)&15);
    uint32_t clock=(descriptor&255)*fc_get_u32(PC_MISSION_CLOCK);
    uint32_t mask=16*step-1;
    for (unsigned row=0;row<16;row++) {
        uint32_t phase=clock+(15-row)*step*(((descriptor>>24)&15)!=0);
        for (unsigned col=0;col<16;col++) {
            uint32_t angle=(phase+(15-col)*step)&mask;
            uint32_t sample=angle<=4095?fc_shift_signed(fc_sine_value(angle,pc_quarter_wave()),shift):0;
            fc_set_u8(FC_TERRAIN_LIGHTS+16*row+col,fc_grid_pulse(sample,base));
        }
    }
}

static uint32_t scroll(uint32_t field) {
    uint32_t speed=(uint32_t)(int8_t)fc_get_u8(field);
    return speed?fc_uv_offset(speed,fc_get_u32(PC_MISSION_CLOCK)).offset:0;
}

void fc_terrain_section_effects(uint32_t section) {
    int index=(int8_t)fc_get_u8(section+PC_SECTION_LIGHT_GRID);
    if (index!=-1 && index!=(int8_t)fc_get_u8(PC_LIGHT_GRID_CURRENT)) {
        fc_set_u8(PC_LIGHT_GRID_CURRENT,index);
        uint32_t descriptor=fc_get_u32(PC_LIGHT_GRIDS+4*index);
        switch (descriptor>>28) {
        case 0:pulse_grid(descriptor);break;
        case 1:folded_grid(descriptor);break;
        }
    }
    uint32_t u=scroll(section+PC_SECTION_SCROLL_U),v=scroll(section+PC_SECTION_SCROLL_V);
    fc_set_u16(FC_TERRAIN_SCROLL,u|(v<<8));
}
