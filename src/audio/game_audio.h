#ifndef FC_GAME_AUDIO_H
#define FC_GAME_AUDIO_H
#include <stdint.h>

/* The saved movie volume also controls the PC radio channel. */
void fc_set_effects_volume(int value);
void fc_set_music_volume(int value);
void fc_set_movie_volume(int value);
int fc_effects_volume(void);
int fc_music_volume(void);
int fc_movie_volume(void);

void fc_game_audio_begin(void);
void fc_game_audio_end(void);
int fc_audio_running(void);
void fc_audio_resource(uint32_t resource);
void fc_reset_samples(void);
void fc_set_listener(unsigned slot,const volatile uint32_t point[3],uint32_t heading);
void fc_audio_tick(unsigned listeners);
void fc_enable_sound(int enabled);
void fc_clear_sound(void);

void fc_sound_event(uint32_t event,uint32_t actor);
void fc_sound_point(uint32_t event,uint32_t x,uint32_t z);
void fc_repeat_sound(uint32_t actor,uint32_t event);
void fc_sound_loop(uint32_t command,uint32_t actor);
void fc_follow_sound(uint32_t event,uint32_t actor);
int fc_add_actor_sound(uint32_t event,uint32_t owner,uint32_t x,uint32_t z);
void fc_move_actor_sound(int index,uint32_t x,uint32_t z);
int fc_actor_sound_priority(int index);
void fc_stop_actor_sound(int index);
int fc_speech_active(void);
#endif
