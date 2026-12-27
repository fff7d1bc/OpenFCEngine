#ifndef FC_NATIVE_BANK_H
#define FC_NATIVE_BANK_H
#include <stdint.h>

/* Blend a three-component request into the existing history. The arrays
   may overlap. Each updated component is visible to the next read. */
void fc_smooth_vector_history(const volatile uint32_t request[3],volatile uint32_t history[3]);
#endif
