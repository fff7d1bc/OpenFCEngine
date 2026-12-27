#ifndef FC_WINDOW_EVENTS_H
#define FC_WINDOW_EVENTS_H

/* Startup may choose to ignore a close request or stop a movie first. */
int fc_window_drain(void);
int fc_poll_quit(void);
void fc_request_exit(void);
void fc_process_events(void);

#endif
