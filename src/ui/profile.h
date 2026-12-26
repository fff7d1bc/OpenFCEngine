#ifndef FC_PROFILE_H
#define FC_PROFILE_H
#include <stddef.h>
#include <stdint.h>
#include "gameplay/player/camera_options.h"
#include "input/pad_layout.h"

#define FC_PROFILE_SLOTS 20u
#define FC_PROFILE_PROGRESS_BYTES 68u
#define FC_PROFILE_PATH_BYTES 4096u
#define FC_PROFILE_LABEL_BYTES 96u

/* Native engine files only. No original save.cfg import, guest memory access,
 * working-directory lookup or UI. Call on the host's UI thread. */
typedef enum fc_profile_status {
    FC_PROFILE_OK = 0,
    FC_PROFILE_EMPTY,
    FC_PROFILE_CORRUPT,
    FC_PROFILE_UNSUPPORTED,
    FC_PROFILE_IO,
    FC_PROFILE_INVALID,
    FC_PROFILE_EXISTS,
    FC_PROFILE_PARTIAL
} fc_profile_status;

typedef struct fc_profile_store {
    char directory[FC_PROFILE_PATH_BYTES]; /* absolute UTF-8, executable-local */
    uint32_t initialized;
    struct fc_pending_preferences *pending; /* only on a private staging copy */
    unsigned unrecovered; /* settings to reconcile on the next full Save */
} fc_profile_store;

typedef struct fc_profile_data {
    uint8_t progress[FC_PROFILE_PROGRESS_BYTES];
    uint64_t saved_utc; /* Unix seconds, independent of display preferences */
    unsigned slot;     /* 1..20 */
    char label[FC_PROFILE_LABEL_BYTES]; /* generated ASCII, never user input */
} fc_profile_data;

/* Use one directory beside the executable for every read and write in a
 * session. Prefer OpenFCEngine names. Reuse an existing older directory
 * in place if it is the only one. Reject unsafe paths without falling
 * through to another profile. Initialization creates no files. */
fc_profile_status fc_profile_init(fc_profile_store *store);
fc_profile_status fc_profile_init_development(fc_profile_store *store);
/* Preserve the original off/on bytes. Ask is saved independently of
 * the answer for the current mission and its automatic continuations. */
enum { FC_RECORD_OFF=0, FC_RECORD_ALWAYS=1, FC_RECORD_ASK=2 };
fc_profile_status fc_profile_recording(const fc_profile_store *store,int *policy,int save);
/* Keep gamepad assignments independent of keyboard bindings and progress.
 * The current device ID is transient and never stored. A cleared action
 * extends the payload with a mask. Custom stick roles use both click
 * positions, the mask and two role IDs. All shorter forms retain left
 * move/turn and no right movement. A failed read leaves the input method
 * and layout untouched. */
fc_profile_status fc_profile_controller(const fc_profile_store *store,int *direct,fc_pad_layout *layout,int save);
/* Keep the two players together. Bad or missing data leaves both intact. */
fc_profile_status fc_profile_camera(const fc_profile_store *store,fc_camera_options players[2],int save);

/* Original 68-byte block, with new admission bounds for known frontend indices,
 * player count, weapon IDs and ammo option selectors. Opaque bytes stay exact.
 * This validates next-mission/frontend progress, never a world snapshot. */
int fc_profile_progress_supported(const uint8_t progress[FC_PROFILE_PROGRESS_BYTES]);

/* Loads validate complete extent, version, kind, slot, CRC and admission before
 * changing output. Missing slot returns EMPTY; failures leave output untouched.
 * Save overwrite=0 cannot replace an existing slot; overwrite=1 is the UI's
 * explicit confirmation. No partial slot is ever published. A late I/O error
 * after atomic replacement can leave the complete new record installed. */
fc_profile_status fc_profile_load(const fc_profile_store *store, unsigned slot,
                                  fc_profile_data *out);
fc_profile_status fc_profile_save(const fc_profile_store *store, unsigned slot,
                                  const uint8_t progress[FC_PROFILE_PROGRESS_BYTES],
                                  int overwrite);

/* The first two stored values are unchanged from the original boolean. */
enum { FC_WINDOWED, FC_FULLSCREEN, FC_BORDERLESS };
/* Separate atomic record: mode is 0..2, bars 0..1, scaling 0..4.
 * A failed read leaves every output unchanged. */
fc_profile_status fc_profile_write_display(const fc_profile_store *store,
                                           int mode, int scaling, int bars);
fc_profile_status fc_profile_read_display(const fc_profile_store *store,
                                          int *mode, int *scaling, int *bars);
/* Remember normal client bounds separately. The requested size identifies
 * the resolution/aspect for which the player adjusted the window. */
typedef struct {int x,y,w,h,requested_w,requested_h;} fc_window_rect;
fc_profile_status fc_profile_window(const fc_profile_store *store,fc_window_rect *rect,int save);
/* Guest effects and music controls, 0..127. Missing file uses PC defaults. */
fc_profile_status fc_profile_write_audio(const fc_profile_store *store,int effects,int music);
fc_profile_status fc_profile_read_audio(const fc_profile_store *store,int *effects,int *music);
/* Desktop mix, independent of the two campaign volume bytes. */
fc_profile_status fc_profile_mix(const fc_profile_store *store,int *speech,int *limiter,int save);
/* Independent of Classic scaling and fullscreen. See scene.h for value ranges. */
fc_profile_status fc_profile_scene(const fc_profile_store *s,int *height,int *aspect,int save);
fc_profile_status fc_profile_presentation(const fc_profile_store *s,int *look,int *pad,int save);
/* Optional world texture selection, separate from the existing look and
 * controller flags. Missing or invalid records leave the caller's choice intact. */
fc_profile_status fc_profile_upscaling(const fc_profile_store *s,int *texture,int save);
/* HD detail flags only. The original look and controller remain independent. */
fc_profile_status fc_profile_details(const fc_profile_store *s,int *details,int save);
fc_profile_status fc_profile_visuals(const fc_profile_store *s,int *visuals,int save);

/* Collect only changed preferences. Reuse the individual record encoders,
 * check all destinations before writing and undo reported write failures.
 * PARTIAL means the prior files could not all be confirmed. Power loss
 * between files still has the existing per-record guarantees. */
typedef struct {
    int save_scene,height,aspect;
    int save_recording,record;
    int save_audio,effects,music;
    int save_controller,direct;
    fc_pad_layout layout;
    int save_presentation,look,pad;
    int save_display,mode,scale,bars;
    int save_upscaling,texture;
    int save_details,details;
    int save_mix,speech,limiter;
    int save_visuals,visuals;
    int save_camera;
    fc_camera_options camera[2];
} fc_profile_preferences;
/* Include failed restores even if the player reverted a choice to its
 * current live value. Only a complete Preferences draft has all values. */
void fc_profile_retry_preferences(const fc_profile_store *store,fc_profile_preferences *draft);
fc_profile_status fc_profile_write_preferences(fc_profile_store *store,fc_profile_preferences edits);
const char *fc_profile_status_string(fc_profile_status status);
#endif
