#ifndef FC_PLAY_SESSION_H
#define FC_PLAY_SESSION_H

#include <stdbool.h>
#include <stdint.h>

/* Calls from the game to the running desktop player. The caller owns
   the game state and the order of these calls. The session owns input
   devices, playback, recording, and the connection to the display. */
void fc_session_pump(void);
int fc_session_pause(void);
typedef struct {
    uint32_t tick,phase,last_dialog;
    uint8_t active,live,leaving,publishing;
} FcBoundary;
enum { FC_CLOSE_INCOMPLETE=1, FC_CLOSE_IN_PAUSE=2 };
int fc_recording_close(FcBoundary state);
void fc_session_window_close(void);
/* Return the code the window service should pass to the exit handler. */
uint32_t fc_session_request_exit(uint32_t requested);
void fc_session_start(void);
uint32_t fc_session_seed(uint32_t seed);
void fc_trace_world(uint32_t update,int loaded);
void fc_session_tick(void);
void fc_session_clock(void);
/* Captured after playback can change the pending command. The sample
   and its publication always consume the same visit. */
typedef struct {
    uint32_t id,sample;
    bool active,live,leaving,published,playback,started;
} FcInputVisit;
_Static_assert(sizeof(FcInputVisit)==16,"input visit");
FcInputVisit fc_session_sample_input(void);
void fc_session_world_update(void);
void fc_session_help(uint32_t event);
void fc_session_loading_bar(uint32_t value);
void fc_session_pa_result(void);
void fc_session_phase(void);
void fc_session_mission_result(void);
void fc_session_load_failure(void);
void fc_session_return_to_menu(void);
void fc_session_check_pixel_format(void);

#endif
