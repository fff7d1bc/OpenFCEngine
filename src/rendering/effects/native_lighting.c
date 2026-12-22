#include "native_lighting.h"
#include "math/native_vector.h"

uint32_t fc_palette_phase(uint32_t rate,uint32_t clock) {
    uint32_t phase=(rate*clock)&4095;
    return phase<2048?phase:4095-phase;
}

FcTint fc_palette_value(unsigned lo,unsigned hi,uint32_t phase) {
    int delta=(int)hi-(int)lo+1;
    int product=delta*(int)phase;
    return (FcTint){(uint8_t)(lo+product/2048),product<0?2047u:0u};
}

uint32_t fc_channel_delta(int16_t rate,uint32_t time) {
    return fc_shift_signed((uint32_t)rate*time,3);
}

uint32_t fc_channel_index(uint32_t sample,unsigned count) {
    return fc_shift_signed((sample+65536)*count,17);
}

uint32_t fc_grid_decay(uint32_t time,unsigned carry) {
    return (uint32_t)((int32_t)(time+carry)/4);
}

uint32_t fc_grid_fold(unsigned remaining,unsigned peak) {
    return remaining>peak?2*peak-remaining:remaining;
}

/* The countdown path truncates to a byte. Only the pulse path clamps. */
uint32_t fc_grid_level(uint32_t folded,uint32_t baseline,unsigned shift) {
    return fc_shift_signed(folded+baseline,shift);
}

FcGridLevels fc_grid_countdown(FcGridSamples cells,uint8_t base,uint8_t shift) {
    shift&=31;
    uint32_t baseline=(uint32_t)base<<shift;
    FcGridLevels levels;
    for (unsigned i=0;i<4;i++) {
        levels.folded[i]=fc_grid_fold(cells.remaining[i],cells.peak[i]);
        levels.brightness[i]=fc_grid_level(levels.folded[i],baseline,shift);
    }
    return levels;
}

uint32_t fc_grid_pulse(uint32_t sample,unsigned base) {
    int32_t value=(int32_t)(sample+base);
    return value<0?0:value>255?255:(uint32_t)value;
}

FcUv fc_uv_offset(uint32_t rate,uint32_t time) {
    if ((int32_t)rate>32) {
        uint32_t flag=((rate-32)*time&1024)?UINT32_MAX:0;
        return (FcUv){flag,flag&28,0};
    }
    uint32_t reverse=rate>>31;
    uint32_t phase=(reverse?0u-rate:rate)*time;
    uint32_t rem=(uint32_t)((int32_t)fc_shift_signed(phase,6)%28);
    return (FcUv){phase,reverse?27-rem:rem,rem};
}
