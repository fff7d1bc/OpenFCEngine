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
int fc_camera_edits(void);
void fc_camera_set(unsigned player,fc_camera_options options);

/* Starting choices and mission requests are independent of the button list. */
static inline unsigned fc_camera_start(fc_camera_options options) {
    return options.start==FC_CAMERA_REMEMBER ? options.last : options.start;
}

#endif
