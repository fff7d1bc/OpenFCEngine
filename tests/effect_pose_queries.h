#ifndef FC_LOCAL_SOCKETS_H
#define FC_LOCAL_SOCKETS_H
#include <stdint.h>

/* Read an effect attachment in the model's own coordinate system. */
void fc_local_socket(uint32_t instance,uint8_t selector,uint8_t alternate,
                     volatile uint32_t point[3]);
void fc_init_effect(uint32_t effect,uint32_t definition);
void fc_refresh_effect_pose(uint32_t definition,uint32_t parent,uint32_t link,
                            const void *context,volatile uint32_t pose[12],
                            volatile uint16_t *width,volatile uint8_t *selector);
uint32_t fc_effect_source_pose(uint32_t owner);
uint32_t fc_effect_anchor(uint32_t source,unsigned policy,int rotate,
                          uint32_t link,uint32_t pose);
#endif
