#ifndef FC_NATIVE_MOVER_H
#define FC_NATIVE_MOVER_H
#include <stdint.h>

uint32_t fc_surface_target(int32_t angle,unsigned code);
uint32_t fc_surface_turn(uint32_t target,int32_t heading);
typedef struct { uint32_t numerator,scaled; } FcImpact;
FcImpact fc_impact_scale(uint32_t speed);
typedef struct { uint32_t base,correction,upper; } FcImpactQuotient;
FcImpactQuotient fc_impact_quotient(uint32_t units,unsigned policy);
typedef struct { unsigned axis; int delta; } FcDisplacement;
FcDisplacement fc_surface_displacement(unsigned index);
uint32_t fc_surface_amount(int32_t amount);
#endif
