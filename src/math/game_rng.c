/* One pair of streams serves both players. Effects can draw from either
   stream between simulation steps. Only a seed starts a new sequence. */
#include "native_rng.h"

static FcRandomState game_random={.scalar=0x89696798u};

void fc_seed_streams(FcRandomState *state,uint32_t seed) {
    state->scalar=seed;
    state->stream[0].cursor=state->stream[1].cursor=FC_RING_WORDS;
    /* The second ring continues the same scalar sequence. */
    for (unsigned s=0;s<2;s++) {
        for (unsigned i=0;i<FC_RING_WORDS;i++) {
            state->scalar=fc_next_seed(state->scalar).value;
            state->stream[s].word[i]=state->scalar;
        }
    }
}

FcDraw fc_draw(FcRandomStream *stream) {
    uint32_t i=fc_draw_slot(stream->cursor);
    stream->cursor=i;
    FcDraw draw=fc_mix_draw(i,stream->word[i],stream->word[fc_draw_lag(i)]);
    stream->word[i]=draw.value;
    return draw;
}

void fc_random_seed(uint32_t seed) {
    fc_seed_streams(&game_random,seed);
}
uint32_t fc_random_primary(void) {
    return fc_draw(&game_random.stream[0]).value;
}
uint32_t fc_random_secondary(void) {
    return fc_draw(&game_random.stream[1]).value;
}
const FcRandomState *fc_random_state(void) {
    return &game_random;
}
