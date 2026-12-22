/* Outside gameplay the front end samples a millisecond clock before and
   after each update. Work done inside the update is excluded from the
   next delta. Preserve both samples, including 32-bit wrap. */
#ifndef FC_NATIVE_MENU_CLOCK_H
#define FC_NATIVE_MENU_CLOCK_H
#include <stdint.h>

enum { FC_MENU_ROW_PERIOD_MS=66, FC_FRONT_WAIT_MS=1 };
typedef struct {
    uint32_t remaining_ms;
    int advance;
} FcMenuAnimation;

static inline FcMenuAnimation fc_menu_animation(uint32_t remaining_ms,uint32_t elapsed_ms) {
    uint32_t next=remaining_ms-elapsed_ms;
    /* Zero is still the old frame. A late update advances only once. */
    return (FcMenuAnimation){next,(int32_t)next<0};
}

static inline uint32_t fc_menu_elapsed(uint32_t last_ms,uint32_t now_ms) {
    return now_ms-last_ms;
}

/* A wait after the closing sample counts toward the next update. */
static inline int fc_menu_idle(uint32_t last_ms,uint32_t begin_ms,
                               uint32_t end_ms,uint32_t action) {
    return !action && last_ms==begin_ms && begin_ms==end_ms;
}

/* All three or six ammunition icons subtract the same elapsed time from
   one timer in list order. With 1 ms steps it expires every 67 rows, so
   each icon gets a turn. Consecutive late steps can starve a whole bank.
   Schedule host waits around the two samples. Never change either clock
   value, the game's subtraction, or the choice of which row advances. */
typedef struct {
    uint32_t remaining_ms, picture_ms, changed_ms;
} FcMenuPacing;

enum {
    FC_MENU_REFRESH_MS=16,       /* host can defer a new picture for 15 ms */
    FC_MENU_FINAL_MS=6*2,        /* six rows, a 1 ms wait can cross two ticks */
    FC_MENU_STATIC_MS=4          /* resume sleeping on an inactive panel */
};

/* While the timer is moving, give the last picture time to appear.
   This wait falls inside the update. Otherwise a deferred presentation
   can land in the next input pump and get charged to every row. */
static inline int fc_menu_picture_wait(FcMenuPacing pace,uint32_t remaining_ms,
                                       uint32_t begin_ms,uint32_t action) {
    if (action || remaining_ms==pace.remaining_ms) return 0;
    return remaining_ms>pace.remaining_ms ||
           fc_menu_elapsed(pace.picture_ms,begin_ms)<FC_MENU_REFRESH_MS;
}

static inline void fc_menu_observe(FcMenuPacing *pace,uint32_t remaining_ms,
                                   uint32_t begin_ms,uint32_t end_ms) {
    if (remaining_ms>pace->remaining_ms) pace->picture_ms=begin_ms;
    if (remaining_ms!=pace->remaining_ms) pace->changed_ms=end_ms;
    pace->remaining_ms=remaining_ms;
}

/* Poll through an imminent expiry to avoid skipping the next icon.
   Never keep polling just because a hidden panel left a low timer. */
static inline int fc_menu_expiring(FcMenuPacing pace,uint32_t end_ms) {
    return pace.remaining_ms<FC_MENU_FINAL_MS &&
           fc_menu_elapsed(pace.changed_ms,end_ms)<FC_MENU_STATIC_MS;
}

/* Timer expiry and a permitted user dismissal set a signed sentinel.
   A zero display selector is a real image, loaded separately from disk. */
static inline int fc_splash_showing(uint32_t selector) {
    return (int32_t)selector>=0;
}
#endif
