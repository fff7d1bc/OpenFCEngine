/* Windows PC contracts from the paired RNG research and captured seed sequences.
   Both streams share one sequence during initialization. All arithmetic wraps
   at word boundaries. A seed of zero stays zero. */
#include "native_rng.h"
#include "native_integer.h"

FcSeedStep fc_next_seed(uint32_t seed) {
    uint32_t hi = fc_asr32(seed, 16) * 16807u;
    uint32_t part = (hi & 0x7fffu) << 16;
    uint32_t folded = (seed & 0xffffu) * 16807u + part + fc_asr32(hi, 15);
    uint32_t correction = folded >> 31 ? 0x7fffffffu : 0;
    return (FcSeedStep){folded - correction, folded, correction, part};
}

void fc_seed_streams(FcRandomState *state, uint32_t seed) {
    for (unsigned s = 0; s < 2; ++s) {
        state->stream[s].cursor = FC_RING_WORDS;
        for (unsigned i = 0; i < FC_RING_WORDS; ++i) {
            seed = fc_next_seed(seed).value;
            state->stream[s].word[i] = seed;
        }
    }
    state->scalar = seed;
}

uint32_t fc_draw_slot(uint32_t cursor) {
    return cursor ? cursor-1 : FC_RING_WORDS-1;
}
uint32_t fc_draw_lag(uint32_t index) {
    return (index+3)%FC_RING_WORDS;
}
FcDraw fc_mix_draw(uint32_t index,uint32_t previous,uint32_t lag) {
    return (FcDraw){index,previous,lag,previous+lag};
}
FcDraw fc_draw(FcRandomStream *stream) {
    uint32_t i=fc_draw_slot(stream->cursor);
    FcDraw draw=fc_mix_draw(i,stream->word[i],stream->word[fc_draw_lag(i)]);
    stream->cursor=i;
    stream->word[i]=draw.value;
    return draw;
}
