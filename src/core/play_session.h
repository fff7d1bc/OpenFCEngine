#ifndef FC_PLAY_SESSION_H
#define FC_PLAY_SESSION_H

#include <stdint.h>

/* Calls from the game to the running desktop player. The caller owns
   the game state and the order of these calls. The session owns input
   devices, playback, recording, and the connection to the display. */
void fc_session_pump(void);
void fc_session_window_message(uint32_t window,uint32_t message);
/* Return the code the window service should pass to the exit handler. */
uint32_t fc_session_request_exit(uint32_t requested);
void fc_session_start(void);
void fc_session_map(int active);
void fc_session_seed(void);
void fc_session_tick(void);
void fc_session_clock(void);
void fc_session_sample_input(void);
void fc_session_publish_input(void);
void fc_session_world_update(void);
void fc_session_animated_tick(uint32_t actor);
void fc_session_marker_tick(uint32_t actor);
/* The window can request a frame between draws, e.g. while Pause is
   closing. Read the current phase then, independently of the last draw. */
unsigned fc_session_current_phase(void);
unsigned fc_session_camera_count(void);
void fc_session_draw(uint32_t head);
void fc_session_unlock(void);
void fc_session_present(void);
void fc_session_help(uint32_t event);
void fc_session_loading_bar(uint32_t value);
void fc_session_effects(int value);
void fc_session_speech_buffer(uint32_t buffer);
void fc_session_pa_result(void);
void fc_session_phase(void);
void fc_session_mission_result(void);
void fc_session_load_failure(void);
void fc_session_return_to_menu(void);
void fc_session_wait_for_resource(void);
void fc_session_check_pixel_format(void);
void fc_session_pad_contact(uint32_t device,uint32_t actor);
void fc_session_signal(uint32_t number,uint32_t message,uint32_t value);
void fc_session_pad_queue(uint32_t actor);
void fc_session_region(uint32_t address,uint32_t actor);
void fc_session_region_script(uint32_t script,uint32_t actor);

#endif
