#ifndef FC_PANEL_H
#define FC_PANEL_H
#include <SDL3/SDL.h>
#include <stddef.h>
#include <stdint.h>
#include "gameplay/player/camera_options.h"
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
/* Display keeps the running output in the panel subtitle. The diagram
 * describes the draft game view, independent of the window size. */
typedef struct {
    int width,height,first_hd,locked;
    const char *aspect,*status;
    unsigned pickers;
    /* Picture Options gives each control a short explanation and shows
       the proposed brightness against a neutral reference. */
    const char *const *descriptions;
    int brightness;
} fc_display_view;
/* 20 intervals for each slider. A pending position belongs to the panel
 * until the pointer is released over the same track. */
typedef struct {
    int step[3],dragging,position;
} fc_audio_view;
/* The browser formats labels and owns every recording. A panel borrows
 * just the visible rows and the selected moment for one visit. */
enum { FC_REPLAYS_PER_PAGE=6 };
typedef struct {
    const char *description,*date,*tag;
    int saved,unavailable;
} fc_replay_caption;
enum fc_review_choice {
    REVIEW_RESUME, REVIEW_MARK, REVIEW_NOTE, REVIEW_FRAME, REVIEW_SPEED,
    REVIEW_BACK, REVIEW_COMPARE, REVIEW_NEXT, REVIEW_STOP, REVIEW_CHOICES,
    REVIEW_SEEK=REVIEW_CHOICES /* The timeline is separate from row navigation. */
};
typedef struct {
    uint64_t (*time_at)(unsigned position);
    int position; /* -1 while idle, otherwise 0..1000 */
    int keyboard;
} fc_replay_track;
typedef struct {
    enum {
        FC_LIBRARY, FC_EMPTY_LIBRARY, FC_RECORDING, FC_DAMAGED_RECORDING,
        FC_DELETE_RECORDING, FC_STORAGE, FC_BOOKMARKS, FC_BOOKMARK,
        FC_EDIT_NOTE, FC_REVIEW
    } screen;
    const char *status;
    union {
        struct {int count,previous; fc_replay_caption item[FC_REPLAYS_PER_PAGE];} list;
        struct {const char *name,*description,*file,*folder;} info;
        struct {
            const char *note,*warning,*clock;
            int progress,caret;
            const int *marks;
            unsigned count;
            fc_replay_track *track;
        } moment;
        int selected;
    };
} fc_replay_view;
enum fc_settings_page {
    FC_SETTINGS_ROWS, FC_SETTINGS_PICKER, FC_SETTINGS_HOME, FC_SETTINGS_DISPLAY, FC_SETTINGS_AUDIO,
    FC_SETTINGS_REPLAY, FC_SETTINGS_CAMERA
};
enum {
    PREF_ROOT=-1, PREF_DISPLAY, PREF_CONTROLS, PREF_AUDIO, PREF_RECORD, PREF_CAMERA,
    PREF_DEFAULTS, PREF_SAVE, PREF_BACK, PREF_ROWS
};
enum {
    CAM_PLAYER, CAM_START, CAM_MISSION, CAM_CYCLE, CAM_RESET=CAM_CYCLE+FC_CAMERA_COUNT,
    CAM_BACK, CAM_ROWS
};
/* Ordinary settings reserve enough cells for the longest choice. A NULL
 * value leaves the row as a centred button. Display groups the same rows
 * by column. A choice list keeps its selection separate from focus. */
typedef struct {
    int cells;
    const char *row[FC_MAX_ROWS];
    /* Optional single-line explanations in the same order as the rows. */
    const char *const *hints;
    /* Update the existing text on size changes, using the settings context. */
    void (*resized)(void *context);
    enum fc_settings_page page;
    union {
        int selected;
        unsigned camera_cycle;
        const char *status;
        const fc_display_view *display;
        fc_audio_view *audio;
        const fc_replay_view *replay;
    };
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
const uint8_t *fc_panel_software_picture(void);
SDL_Surface *fc_panel_classic_frame(const uint8_t *history);
/* Keep one backdrop for the whole pause dialog, including nested panels. */
void fc_panel_pause_begin(void);
/* Replace a paused viewer's backdrop only on success. Borrow the
 * supplied pixels for this call. HD readbacks are bottom up. */
int fc_panel_pause_image(SDL_Surface *frame,int hd);
void fc_panel_pause_end(void);
/* Between replay pause panels, show just the captured frame. Release the
 * inspector before opening a note or seeking. Return 0 on dismissal and
 * -1 for an unavailable frame. A nonzero deadline in SDL ticks also
 * lets recent pictures play up to the paused simulation. */
enum { FC_INSPECT_STEP=1, FC_INSPECT_NOTE, FC_INSPECT_REWIND, FC_INSPECT_NEXT,
       FC_INSPECT_MARK, FC_INSPECT_PREVIOUS, FC_INSPECT_COMPARE };
int fc_panel_inspect_frame(int (*abort_check)(void *),Uint64 until);
/* Normal returns update both drafts. Interrupted (0) and unavailable (-1)
   comparisons leave them alone. */
int fc_panel_compare(int *look,int *texture);
int fc_panel_compare_replay(int look,int texture,int (*abort_check)(void *));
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
