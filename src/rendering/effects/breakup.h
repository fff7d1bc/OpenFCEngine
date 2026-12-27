#ifndef FC_BREAKUP_H
#define FC_BREAKUP_H
#include <stdint.h>
typedef struct FcBreakupStart {
    uint32_t source,owner;
    const void *overrides;
    uint8_t selector;
} FcBreakupStart;

/* The effect placement is borrowed only while creating the fragments.
   A NULL motion omits inherited velocity. Piece launch normalizes center. */
int fc_fragment_base(uint32_t owner,const void *overrides,volatile uint32_t motion[3]);
void fc_piece_speed(uint32_t owner,volatile uint32_t center[3],const volatile uint32_t *motion,
                    volatile uint16_t *pitch,volatile uint16_t *yaw,
                    volatile uint32_t *gravity,volatile uint32_t velocity[3]);
int fc_start_fragments(uint32_t owner,const void *overrides);
int fc_emit_fragments(uint32_t owner,const void *overrides);
#endif
