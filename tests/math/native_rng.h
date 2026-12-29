#ifndef FC_NATIVE_RNG_H
#define FC_NATIVE_RNG_H
#include <stdint.h>
#include <stddef.h>

enum { FC_RING_WORDS = 20 };
typedef struct {
    uint32_t word[FC_RING_WORDS], cursor;
} FcRandomStream;
typedef struct {
    FcRandomStream stream[2];
    uint32_t scalar;
} FcRandomState;

_Static_assert(FC_RING_WORDS==20 && sizeof(FcRandomStream)==84 &&
               offsetof(FcRandomStream,cursor)==80 && _Alignof(FcRandomStream)==4 &&
               sizeof(FcRandomState)==172 && offsetof(FcRandomState,scalar)==168,
               "random stream snapshot layout");

/* The desktop player has one shared world, including split screen.
   Simulation, script and rendering requests advance it in call order. */
void fc_random_seed(uint32_t seed);
uint32_t fc_random_primary(void);
FcRandomState fc_random_snapshot(void);
#endif
