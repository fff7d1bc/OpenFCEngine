#ifndef FC_MODEL_CONTACT_H
#define FC_MODEL_CONTACT_H
#include <stdint.h>

/* Standalone host fixtures only. High half for the first instance, low half for the second. */
uint32_t fc_model_overlap(uint32_t first,uint32_t second);
uint32_t fc_flight_height(uint32_t position);
#endif
