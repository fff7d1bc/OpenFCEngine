/* Player choices use PC camera IDs in the same order as the HUD. */
#ifndef FC_CAMERA_OPTIONS_H
#define FC_CAMERA_OPTIONS_H
#include <stdint.h>

enum {
    FC_CAMERA_CROWD=5, FC_CAMERA_COUNT=7,
    FC_CAMERA_REMEMBER=FC_CAMERA_COUNT,
    FC_CAMERA_ALL=(1u<<FC_CAMERA_COUNT)-1
};
typedef struct { uint8_t start,cycle,allow_mission,last; } fc_camera_options;

static inline fc_camera_options fc_camera_defaults(void) {
    return (fc_camera_options){0,FC_CAMERA_ALL,1,0};
}
static inline int fc_camera_valid(fc_camera_options options) {
    return options.start<=FC_CAMERA_REMEMBER && options.cycle && options.cycle<=FC_CAMERA_ALL &&
           options.allow_mission<=1 && options.last<FC_CAMERA_COUNT;
}
static inline int fc_camera_equal(fc_camera_options a,fc_camera_options b) {
    return a.start==b.start && a.cycle==b.cycle && a.allow_mission==b.allow_mission && a.last==b.last;
}

fc_camera_options fc_camera_get(unsigned player);
void fc_camera_remember(unsigned player,unsigned mode);
void fc_camera_set(unsigned player,fc_camera_options options);

static inline fc_camera_options fc_camera_for_player(unsigned player) {
    if (player<2) {
        fc_camera_options options=fc_camera_get(player);
        if (fc_camera_valid(options)) return options;
    }
    return fc_camera_defaults();
}

/* Keep the original guest access sequence when neither player needs an
   override during play. A fixed starting view only matters at spawn. */
static inline int fc_camera_custom_controls(void) {
    for (unsigned i=0;i<2;i++) {
        fc_camera_options options=fc_camera_for_player(i);
        if (options.cycle!=FC_CAMERA_ALL || options.start==FC_CAMERA_REMEMBER ||
            !options.allow_mission) return 1;
    }
    return 0;
}

/* Starting choices and mission requests are independent of the button list. */
static inline unsigned fc_camera_start(fc_camera_options options) {
    return options.start==FC_CAMERA_REMEMBER ? options.last : options.start;
}

/* Both Crowd Control views require the same region. If neither is
   available, resume the list at its first ordinary view. A list made
   entirely of restricted views always has Standard as a safe fallback. */
static inline unsigned fc_camera_outside(fc_camera_options options) {
    for (unsigned mode=0;mode<FC_CAMERA_CROWD;mode++)
        if (options.cycle&(1u<<mode)) return mode;
    return 0;
}

static inline unsigned fc_camera_next(fc_camera_options options,unsigned current) {
    for (unsigned i=0;i<FC_CAMERA_COUNT;i++) {
        current=current>=FC_CAMERA_COUNT-1 ? 0 : current+1;
        if (options.cycle&(1u<<current)) return current;
    }
    return 0;
}
#endif
