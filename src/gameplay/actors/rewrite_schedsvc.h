#ifndef FC_REWRITE_SCHEDSVC_H
#define FC_REWRITE_SCHEDSVC_H
#include <stdint.h>

/* Shared by mission registration and the offline actor listing. */
#define FC_CACT_LOADERS(X) \
    X(87,fc_load_visual_effect) \
    X(88,fc_load_strand_or_pieces_effect) \
    X(89,fc_load_visual_effect) \
    X(90,fc_load_strand_or_pieces_effect) \
    X(91,fc_load_effect_aggregate) \
    X(92,fc_load_ring_effect) \
    X(93,fc_load_visual_effect) \
    X(94,fc_load_cloud_effect) \
    X(95,fc_load_mission_region) \
    X(96,fc_load_mission_prop) \
    X(97,fc_load_permanent_sprite) \
    X(98,fc_load_actor_fire_config) \
    X(99,fc_load_player_weapon)
#endif
