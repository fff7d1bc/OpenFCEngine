#ifndef FC_DAMAGE_H
#define FC_DAMAGE_H
#include "gameplay/actors/actor_callbacks.h"

uint32_t fc_actor_packet(uint32_t actor,const FcDamagePacket *packet);
void fc_actor_contact(FcActorMessage message);
void fc_player_contact(FcActorMessage message);
void fc_player_hit(uint32_t actor,uint32_t amount,uint32_t id);

void fc_area_damage(const volatile uint32_t origin[3],uint32_t power,uint32_t radius,uint32_t source);
void fc_ring_damage(const volatile uint32_t origin[3],uint32_t power,uint32_t radius,
                    uint32_t inner,uint32_t source,uint8_t planes);
void fc_cone_damage(const volatile uint32_t origin[3],uint32_t power,uint32_t radius,
                    uint32_t inner,const volatile uint32_t direction[3],uint32_t threshold,
                    uint32_t source);
#endif
