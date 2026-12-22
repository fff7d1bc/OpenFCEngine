#ifndef FC_NATIVE_BANK_H
#define FC_NATIVE_BANK_H
#include <stdint.h>

/* One component of the per-call filter shared by movement and guidance.
   The adapter also needs the weighted prior value and shift carry. */
typedef struct { uint32_t value, weighted, carry; } FcBankStep;
FcBankStep fc_bank_step(uint32_t history, uint32_t request);

#endif
