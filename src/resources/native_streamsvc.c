#include "native_streamsvc.h"

/* Level 32 retains the original intensity. Brighter levels saturate
   each five-bit channel independently. */
uint32_t fc_stream_lit(uint32_t channel,uint32_t level) {
    uint32_t v=(channel*level+16)>>5;
    return v>31?31:v;
}

/* The palette search measures absolute differences between squared
   channel intensities. It narrows candidates by a weighted brightness
   bucket and searches the two halves of the lookup table separately. */
uint32_t fc_stream_square(uint32_t colour,unsigned shift) {
    uint32_t channel=(colour>>shift)&31;
    return channel*channel;
}

uint32_t fc_stream_distance(uint32_t a,uint32_t b) {
    return a>b ? a-b : b-a;
}

uint32_t fc_stream_range(uint32_t colour) {
    uint32_t r=(colour>>10)&31,g=(colour>>5)&31,b=colour&31;
    return ((5*(r+g+b)+g)>>1)+((colour&0x8000)?512:0);
}

/* Producer and consumer compare the incremented cursor as a signed
   word. Preserve the consumer's handling of an out-of-range value. */
uint32_t fc_stream_advance(uint32_t index,uint32_t capacity) {
    ++index;
    return (int32_t)index<(int32_t)capacity ? index : 0;
}

/* RGB555 on disk uses five green bits. Make space for the sixth
   green bit used by the PC surface. The store truncates to 16 bits. */
uint32_t fc_stream_colour(uint16_t rgb555) {
    return ((rgb555&0xffe0u)<<1)|(rgb555&31u);
}

/* The first complete 30-unit interval selects frame zero. Negative
   elapsed times can occur before a scheduled start. */
int32_t fc_stream_frame(uint32_t elapsed) {
    return (int32_t)elapsed/FC_RADIO_INTERVAL-1;
}
