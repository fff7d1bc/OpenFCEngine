#ifndef FC_MAINMENU_H
#define FC_MAINMENU_H
/* Installed after frontend registration, before opening the SDL window.
 * Only interactive menu probes receive an output directory. */
void fc_mainmenu_init(const char *logs);
int fc_mainmenu_active(void);
static inline int fc_mainmenu_fits(int w,int h){return w>=160 && h>=120;}
struct SDL_Window;
/* Called only when setup can present without waiting for a FIFO slot. */
int fc_mainmenu_refresh_due(struct SDL_Window *window,unsigned elapsed_ms);
/* Consume a completed selection after the SDL input batch. */
int fc_mainmenu_take_replays(void);
#endif
