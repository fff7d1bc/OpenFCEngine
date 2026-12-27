#ifndef FC_PLAYER_CAMERA_H
#define FC_PLAYER_CAMERA_H
#include <stdint.h>

void fc_sample_latch(uint32_t buttons,uint32_t latch);
void fc_select_camera(uint32_t slot);
void fc_prepare_camera_heights(void);
void fc_start_camera(uint32_t actor,unsigned mode);
void fc_frame_players(void);
void fc_update_camera(uint32_t actor,uint32_t delta,uint32_t steps);

#endif
