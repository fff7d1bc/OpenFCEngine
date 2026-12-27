#ifndef FC_EFFECT_POSE_H
#define FC_EFFECT_POSE_H
#include <stdint.h>

uint32_t fc_effect_source_pose(uint32_t owner);
void fc_init_effect(uint32_t effect,uint32_t definition);
void fc_refresh_effect_pose(uint32_t definition,uint32_t parent,uint32_t link,
                            const void *context,volatile uint32_t pose[12],
                            volatile uint16_t *width,volatile uint8_t *selector);
const volatile uint32_t *fc_effect_origin(uint32_t source,unsigned policy,uint32_t link,
                                           const volatile uint32_t pose[12]);
uint32_t fc_effect_anchor(uint32_t source,unsigned policy,int rotate,
                          uint32_t link,uint32_t pose);
#endif
