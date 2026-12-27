#include "window_events.h"
#include "core/play_session.h"

int fc_poll_quit(void) {
    /* Deliver a recorded close before looking for newly arrived input. */
    fc_session_pump();
    return fc_window_drain();
}

void fc_process_events(void) {
    if (fc_poll_quit()) fc_request_exit();
}
