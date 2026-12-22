#ifndef FC_NATIVE_STREAMSVC_H
#define FC_NATIVE_STREAMSVC_H
#include <stdint.h>

uint32_t fc_stream_lit(uint32_t channel,uint32_t level);
uint32_t fc_stream_square(uint32_t colour,unsigned shift);
uint32_t fc_stream_distance(uint32_t a,uint32_t b);
uint32_t fc_stream_range(uint32_t colour);
uint32_t fc_stream_advance(uint32_t index,uint32_t capacity);
uint32_t fc_stream_colour(uint16_t rgb555);
/* The radio clock counts 300 units per second. Advance ten frames in
   that time, even when the game draws many more pictures. */
enum { FC_RADIO_INTERVAL=30 };
int32_t fc_stream_frame(uint32_t elapsed);
#endif
