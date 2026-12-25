#ifndef FC_PANEL_H
#define FC_PANEL_H
#include <SDL3/SDL.h>
#include <stddef.h>
#include <stdint.h>
#include "input/pad.h"
SDL_Surface *fc_ribbon(const char *text,int scale,int flip);
/* Prefix a body line with this marker for an amber section heading. */
#define FC_PANEL_HEADING "\001"
/* ARGB tint over the setup screen. The metal grips keep this finish
   both before a dialog opens and while it is on top. */
#define FC_PANEL_SHADE 0x99000416u
/* Menus share a 640x480 layout. Half-unit details are positioned in
   output pixels even when the game itself runs at a lower resolution. */
/* The remapper keeps the ten action IDs and Back in their original
 * slots. The second column uses a separate range of focus IDs. */
enum { FC_BACK=-1, FC_REVERSE=100, FC_BUTTON=300, FC_REMAP_BACK=FC_PAD_ACTIONS,
       FC_UNMAP=FC_REMAP_BACK+1, FC_REMAP_ITEMS=FC_UNMAP+FC_PAD_ACTIONS,
       FC_MAX_ROWS=FC_REMAP_ITEMS };
_Static_assert(FC_MAX_ROWS<32,"panel inactive bits must fit in unsigned");
typedef struct {
    const char *title, *body;
    int rows, focus;
    const char *labels[FC_MAX_ROWS];
    unsigned inactive;
} fc_panel;
/* Settings share two columns. Reserve enough cells for the longest
 * choice on the page, even when it isn't selected. A NULL value leaves
 * the row as an ordinary centred button. */
typedef struct {
    int cells;
    const char *row[FC_MAX_ROWS];
    /* Optional single-line explanations in the same order as the rows. */
    const char *const *hints;
    /* Update the existing text on size changes, using the settings context. */
    void (*resized)(void *context);
} fc_panel_values;
/* The controls pages share the ordinary panel loop, including Pause.
 * The guide shows the pending binding table, or the live table in play. */
typedef enum {
    FC_CONTROLS_HOME, FC_CONTROLS_PRESET, FC_CONTROLS_TEST,
    FC_CONTROLS_PAUSE, FC_CONTROLS_KEYBOARD, FC_CONTROLS_REMAP, FC_CONTROLS_STICKS
} fc_controls_page;
typedef struct {
    fc_controls_page page;
    int direct,report_shortcut,listening,follow_auto,report_f9;
    const fc_pad_layout *layout;
    const fc_pad_info *info;
    const struct fc_key_guide *keyboard;
} fc_control_view;
int fc_panel_controls(fc_panel *panel,const fc_control_view *view,
                      int (*refresh)(void *),void *context);
void fc_panel_init(int scripted, int (*pump)(void), const char *captures);
/* Ordinary selections play in the panel loop. Owners of extra paging
   shortcuts acknowledge them only when they turn a page. */
void fc_panel_click(void);
int fc_panel_active(void);
void fc_panel_paint(SDL_Renderer *renderer,const SDL_Rect *fit,int extended_width);
void fc_panel_close(void);
void fc_panel_game_frame(const uint8_t *px,int w,int h,int pitch,int bpp);
/* Keep one backdrop for the whole pause dialog, including nested panels. */
void fc_panel_pause_begin(void);
void fc_panel_pause_end(void);
/* Between replay pause panels, show just the captured frame. Right requests
   one step (1). Return 0 to dismiss, -1 if the frame is unavailable. */
int fc_panel_inspect_frame(int (*abort_check)(void *));
/* Normal returns update both drafts. Interrupted (0) and unavailable (-1)
   comparisons leave them alone. */
int fc_panel_compare(int *look,int *texture);
const char *fc_panel_texture_name(int mode);
int fc_panel_show(fc_panel *panel);
/* Returns 1 for an explicitly saved note. Cancel leaves an empty string.
   Optional owner check receives NULL and can return -1 to dismiss. */
int fc_panel_note(char *text,size_t capacity,int (*abort_check)(void *));
void fc_panel_pc_guide(void);
/* A refresh may change text in place, keeping row and line counts fixed. */
int fc_panel_settings(fc_panel *panel,const fc_panel_values *values,
                      int (*refresh)(void *),void *context);
/* Keyboard and pointer keep selecting rows. A fresh gamepad press
 * returns FC_BUTTON plus the physical control index. */
int fc_panel_bind_input(fc_panel *panel,const fc_control_view *view,SDL_JoystickID device);
#endif
