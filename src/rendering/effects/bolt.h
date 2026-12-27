#ifndef FC_BOLT_H
#define FC_BOLT_H
#include <stdint.h>

/* Exhaustion suppresses the travelling effect only. The caller still
   delivers its impact and endpoint effect. */
void fc_emit_bolt(uint32_t span,int16_t width,uint32_t speed,uint32_t colour,
                  const volatile uint32_t start[3],const volatile uint32_t end[3]);

#endif
