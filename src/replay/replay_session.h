#ifndef FC_REPLAY_SESSION_H
#define FC_REPLAY_SESSION_H
#include <stdint.h>
#include <stdio.h>

/* The owner window keeps its menu, profile and unsaved game. The same
   EXE watches one visit in an isolated window with a fresh simulation.
   The command-line --replay tool remains independent. */
int fc_watching(void);
int fc_replay_load(void);
int fc_watch_stopping(void);
FILE *fc_watch_open(const char *token);
uint32_t fc_watch_custom_bytes(void);
int fc_watch_validate(const char *archive,const char *sha,int custom,const uint8_t *progress);
void fc_watch_poll(unsigned tick);
void fc_watch_step(unsigned tick,unsigned delta);
void fc_watch_picture(unsigned tick,const uint8_t *pixels);
void fc_watch_drift(unsigned tick);
void fc_watch_finish(int completed);
void fc_watch_library_poll(void);

/* Pause just the active mixer for replay windows and viewer panels. */
int fc_watch_hold_audio(int hold);
/* Keep the game mixer running during a seek or a speed change. */
void fc_watch_silence(int silent);
#endif
