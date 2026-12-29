#ifndef FC_RANDOM_CHECK_H
#define FC_RANDOM_CHECK_H
#include "math/native_rng.h"
#include <string.h>

/* A detached stream can predict the next decision without consuming a
   draw in the running simulation. Only host fixtures link these routines. */
typedef struct {
    uint32_t slot,previous,addend,value;
} FcDraw;
_Static_assert(sizeof(FcDraw)==16 && offsetof(FcDraw,value)==12,
               "detached random draw layout");
uint32_t fc_random_secondary(void);
void fc_seed_streams(FcRandomState *state,uint32_t seed);
FcDraw fc_draw(FcRandomStream *stream);

static inline int random_matches(const FcRandomState *expected) {
    FcRandomState actual=fc_random_snapshot();
    return !memcmp(&actual,expected,sizeof actual);
}
#endif
