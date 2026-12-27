/* Legacy display policy shared by mode setup, window updates and
   presentation. Quantities are 32-bit even on a wider host. */
#ifndef FC_NATIVE_DISPLAY_POLICY_H
#define FC_NATIVE_DISPLAY_POLICY_H
#include <stdint.h>

/* The PC client sits at the origin of a 640 by 480 work area. The host
   scales that picture independently of the current desktop size. */
enum { FC_WINDOW_MODE=4, FC_WORK_WIDTH=640, FC_WORK_HEIGHT=480 };

static inline int fc_display_less(uint32_t a,uint32_t b) {
    return (a^0x80000000u)<(b^0x80000000u);
}

static inline uint32_t fc_display_last_pixel(uint32_t origin,uint32_t size) {
    return origin+size-1;
}
typedef struct {
    uint32_t index;
    int limited;
} FcDisplayWindowMode;

static inline FcDisplayWindowMode fc_display_window_mode(uint32_t request,uint32_t limit) {
    int limited=fc_display_less(limit,request);
    return (FcDisplayWindowMode){limited?limit:request,limited};
}

/* A window request within the desktop limit ignores setup failure.
   Fullscreen and limited requests require an exact success byte. */
static inline int fc_display_mode_accepted(int require_one,uint32_t result) {
    return !require_one || (uint8_t)result==1;
}

enum { FC_DISPLAY_OK=0, FC_DISPLAY_ERROR=15 };

/* The software driver decides the entire submission before presenting.
   Suspension is a successful no-op. A requested clear still follows a
   failed present, using the same color. */
typedef enum {
    FC_DISPLAY_SKIP, FC_DISPLAY_PRESENT_ONLY, FC_DISPLAY_PRESENT_CLEAR
} FcDisplayAction;
typedef struct {
    unsigned code;
    FcDisplayAction action;
} FcDisplaySubmission;

static inline FcDisplaySubmission fc_display_submit(int active,int suspended,int clear) {
    if (!active) return (FcDisplaySubmission){FC_DISPLAY_ERROR,FC_DISPLAY_SKIP};
    if (suspended) return (FcDisplaySubmission){FC_DISPLAY_OK,FC_DISPLAY_SKIP};
    return (FcDisplaySubmission){
        FC_DISPLAY_OK,clear?FC_DISPLAY_PRESENT_CLEAR:FC_DISPLAY_PRESENT_ONLY
    };
}
#endif
