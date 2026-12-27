#ifndef FC_MODEL_DRAW_H
#define FC_MODEL_DRAW_H
#include <stdint.h>
#include "rendering/view/project_points.h"

/* Attributes can belong to the owning actor or to a local draw override.
   Only the original view's visibility is reported back to simulation. */
int fc_admit_model(uint32_t instance,const void *attributes,uint32_t groups);
void fc_set_model_uv(uint32_t u,uint32_t v);
void fc_model_socket(uint32_t instance,uint32_t slot,void *out);
void fc_model_view(uint32_t pose,volatile uint32_t out[12]);
void fc_model_packets(uint32_t instance,int tinted,uint32_t groups);
void fc_draw_model_pieces(uint32_t instance,uint32_t groups,uint32_t motion,uint32_t selection);
int fc_draw_fragment(unsigned corners,uint8_t command,uint32_t material,const FcProjectedPoint points[5]);

#endif
