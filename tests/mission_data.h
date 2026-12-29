#ifndef FC_MISSION_DATA_H
#define FC_MISSION_DATA_H
#include <stdint.h>

void fc_reset_level_catalogues(void);
void fc_begin_level_math(void);
void fc_end_level_math(void);
void fc_reset_fire_configs(void);
void fc_begin_level_data(void);
void fc_begin_level_entities(void);
void fc_end_level_entities(void);
void fc_end_level_data(void);
void fc_release_fragments(void);
void fc_release_pyramid(void);
uint32_t fc_create_camera(void);
void fc_load_level_rules(uint32_t resource);
void fc_load_stream_index(uint32_t resource);

#endif
