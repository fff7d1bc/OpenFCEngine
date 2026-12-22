#ifndef FC_MAINMENU_H
#define FC_MAINMENU_H
/* Installed after frontend registration, before opening the SDL window.
 * Only interactive menu probes receive an output directory. */
void fc_mainmenu_init(const char *logs);
/* Consume a completed selection after the SDL input batch. */
int fc_mainmenu_take_replays(void);
#endif
