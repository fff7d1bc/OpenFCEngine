#ifndef FC_NATIVE_RNG_H
#define FC_NATIVE_RNG_H
#include <stdint.h>

enum { FC_RING_WORDS = 20 };
typedef struct {
    uint32_t word[FC_RING_WORDS], cursor;
} FcRandomStream;
typedef struct {
    FcRandomStream stream[2];
    uint32_t scalar;
} FcRandomState;

typedef struct {
    uint32_t value, folded, correction, high_component;
} FcSeedStep;
typedef struct {
    uint32_t slot, previous, addend, value;
} FcDraw;

FcSeedStep fc_next_seed(uint32_t seed);
void fc_seed_streams(FcRandomState *state, uint32_t seed);
/* The caller admits cursors 0..20, with 20 representing initial state. */
uint32_t fc_draw_slot(uint32_t cursor);
uint32_t fc_draw_lag(uint32_t index);
FcDraw fc_mix_draw(uint32_t index,uint32_t previous,uint32_t lag);
FcDraw fc_draw(FcRandomStream *stream);

/* The desktop player has one shared world, including split screen.
   Simulation, script and rendering requests advance it in call order. */
void fc_random_seed(uint32_t seed);
uint32_t fc_random_primary(void);
uint32_t fc_random_secondary(void);
const FcRandomState *fc_random_state(void);
#endif
