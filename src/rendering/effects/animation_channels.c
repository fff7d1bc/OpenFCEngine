/* Terrain and model channels select stored UV frames. Their timers use
   different units, and a surface wave can change the next channel's step. */
#include "gameplay/rewrite_session_layout.h"
#include "animation_channels.h"
#include "native_lighting.h"
#include "math/native_rng.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"

enum { FOUR_CORNERS=1, REVERSE=2, PAUSED=4 };

static void tick_palettes(uint32_t clock) {
    for (uint32_t node=fc_get_u32(PC_MODEL_PALETTES);node;node=fc_get_u32(node)) {
        uint32_t palette=fc_get_u32(node+4);
        /* Each repeat uses the same key and the same scene clock. */
        for (int32_t n=(int32_t)fc_get_u32(node+8);n>0;n--) {
            uint32_t phase=fc_palette_phase(fc_get_u8(node+13),clock);
            uint32_t dest=palette+12*fc_get_u8(node+12);
            for (unsigned c=0;c<3;c++) {
                unsigned lo=fc_get_u8(node+14+c),hi=fc_get_u8(node+17+c);
                fc_set_u8(dest+5+c,fc_palette_value(lo,hi,phase).byte);
            }
        }
    }
}

static void decay_grid(uint32_t elapsed) {
    /* The carry comes from the quotient. Each expired cell draws once,
       in ascending order, from the shared simulation stream. */
    uint32_t step=fc_grid_decay(elapsed,fc_get_u8(PC_GRID_CLOCK));
    fc_set_u8(PC_GRID_CLOCK,step&3);
    for (unsigned i=0;i<PC_GRID_SAMPLE_COUNT;i++) {
        uint32_t value=fc_get_u8(PC_GRID_REMAINING+i)-step;
        if ((int32_t)value<0) {
            unsigned peak=64+(fc_random_primary()&63);
            fc_set_u8(PC_GRID_PEAKS+i,peak);
            value=2*peak;
        }
        fc_set_u8(PC_GRID_REMAINING+i,value);
    }
}

static void discrete_frame(uint32_t p,unsigned mode,unsigned flags) {
    uint8_t count=fc_get_u8(p),index=fc_get_u8(p+1);
    switch (mode) {
    case 0:
        if (++index==count) index=0;
        break;
    case 1:
        if (!index) index=count;
        --index;
        break;
    case 2:
        if (flags&REVERSE) {
            if (index) --index;
            else {
                index=1;
                fc_set_u8(p+3,flags^REVERSE);
            }
        } else if (++index==count) {
            index=count-2;
            fc_set_u8(p+3,flags^REVERSE);
        }
        break;
    case 3: {
        uint32_t draw=fc_random_primary();
        index=count?draw%count:0;
        break;
    }
    default: return;
    }
    fc_set_u8(p+1,index);
}

static int periodic_frame(uint32_t p,unsigned mode,uint32_t step) {
    uint32_t phase=(fc_get_u16(p+6)+step)&0x7fff;
    fc_set_u16(p+6,phase);
    uint32_t sine,cosine;
    fc_sincos((phase>>3)&(mode==17?4095:2047),pc_quarter_wave(),&sine,&cosine);
    unsigned count=fc_get_u8(p);
    uint32_t index=fc_channel_index(mode==17?sine:cosine,count);
    if ((int32_t)index>=(int32_t)count) index=count-1;
    if (index==fc_get_u8(p+1)) return 0;
    fc_set_u8(p+1,index);
    return 1;
}

static void tick_channels(uint32_t head,uint32_t elapsed,int surface) {
    for (uint32_t node=head;node;node=fc_get_u32(node)) {
        uint32_t p=node+12;
        for (int32_t i=0;i<(int32_t)fc_get_u32(node+8);i++,p+=PC_CHANNEL_BYTES) {
            unsigned flags=fc_get_u8(p+3);
            if (flags&PAUSED) continue;
            unsigned mode=fc_get_u8(p+2);
            if (mode>=16) {
                uint32_t step=fc_channel_delta((int16_t)fc_get_u16(p+4),elapsed);
                /* A surface keeps the scaled step across list boundaries. */
                if (surface) elapsed=step;
                if (!periodic_frame(p,mode,step)) continue;
            } else {
                uint16_t time=fc_get_u16(p+6)-elapsed;
                if ((int16_t)time>0) {
                    fc_set_u16(p+6,time);
                    continue;
                }
                fc_set_u16(p+6,time+fc_get_u16(p+4));
                discrete_frame(p,mode,flags);
            }

            unsigned width=flags&FOUR_CORNERS?8:6;
            uint32_t src=fc_get_u32(p+8)+width*fc_get_u8(p+1);
            uint32_t dest=fc_get_u32(p+12);
            /* A later read can see an earlier write in overlapping frames. */
            for (unsigned j=0;j<width;j+=2) fc_set_u16(dest+j,fc_get_u16(src+j));
        }
    }
}

void fc_tick_materials(uint32_t elapsed) {
    tick_channels(fc_get_u32(PC_TERRAIN_MATERIALS),elapsed,0);
    if (fc_get_u8(PC_GRID_DYNAMIC)) decay_grid(elapsed);
}

void fc_tick_surfaces(uint32_t elapsed) {
    tick_palettes(fc_get_u32(PC_MISSION_CLOCK));
    tick_channels(fc_get_u32(PC_MODEL_SURFACES),elapsed,1);
}
