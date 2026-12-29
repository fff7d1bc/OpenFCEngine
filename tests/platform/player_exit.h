#ifndef FC_PLAYER_EXIT_H
#define FC_PLAYER_EXIT_H

/* An orderly exit finalizes open visits and recordings. A fatal invariant
   failure must never mark an incomplete recording as replayable. */
_Noreturn void fc_exit_player(int code);
_Noreturn void fc_player_fatal(const char *format,...);

#endif
