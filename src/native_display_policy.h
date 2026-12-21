/* Legacy display policy shared by mode setup, window updates and
   presentation. Quantities are 32-bit even on a wider host. */
#ifndef FC_NATIVE_DISPLAY_POLICY_H
#define FC_NATIVE_DISPLAY_POLICY_H
#include "native_displayinit.h"

/* Desktop limits, window positions and spans use signed comparisons.
   Subtractions and address products keep their low 32 bits. */
static inline int fc_display_less(uint32_t a,uint32_t b) {
    return (a^0x80000000u)<(b^0x80000000u);
}

/* Both client clipping and window placement clamp their leading edges
   to the work area. For a clipped client this delta also skips source
   pixels. A zero delta leaves the original edge untouched. */
static inline uint32_t fc_display_clip_pixels(uint32_t edge,uint32_t minimum) {
    return fc_display_less(edge,minimum)?minimum-edge:0;
}
static inline uint32_t fc_display_last_pixel(uint32_t origin,uint32_t size) {
    return origin+size-1;
}
static inline uint32_t fc_display_row_bytes(uint32_t left,uint32_t right) {
    /* The window copy uses exclusive RECT edges and 16-bit pixels. */
    return 2u*(right-left);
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

typedef enum {
    FC_DISPLAY_PROBE, FC_DISPLAY_SCAN_NEXT, FC_DISPLAY_FALLBACK
} FcDisplayScan;

/* Highest-mode bookkeeping accepts any nonzero byte. The upward scan
   is stricter, even for the last candidate. */
static inline FcDisplayScan fc_display_scan(uint8_t available,int at_end) {
    if (available==1) return FC_DISPLAY_PROBE;
    return at_end?FC_DISPLAY_FALLBACK:FC_DISPLAY_SCAN_NEXT;
}

/* A flip chain owns one attached back buffer. A separate buffer needs a
   clipper and leaves the descriptor's count field untouched after clear. */
typedef struct {
    uint32_t flags,caps,back_count;
} FcDisplayPrimary;
static inline FcDisplayPrimary fc_display_primary(int full,int hardware,int system) {
    enum {
        caps=1,back_count=0x20,primary=0x200,flip=0x10,complex_surface=8
    };
    if (di_flip_chain(full,hardware,system))
        return (FcDisplayPrimary){caps|back_count,primary|flip|complex_surface,1};
    return (FcDisplayPrimary){caps,primary,0};
}
#define FC_DISPLAY_UNSUPPORTED_MODE 0x8876024eu
static inline int fc_display_warn_mode(FcDisplayPrimary primary,uint32_t result) {
    return !primary.back_count && result==FC_DISPLAY_UNSUPPORTED_MODE;
}

/* Device creation retries any failure once. Surface operations only
   retry a loss, and only after a successful restore. */
#define FC_DISPLAY_LOST 0x887601c2u
enum { FC_DISPLAY_OK=0, FC_DISPLAY_ERROR=15 };
typedef enum {
    FC_DISPLAY_FIRST, FC_DISPLAY_RESTORE, FC_DISPLAY_RETRY
} FcDisplayStep;
typedef uint32_t (*FcDisplayCall)(void *context,FcDisplayStep step);
typedef struct {
    FcDisplayStep step;
    uint32_t result;
} FcDisplayAttempt;

static inline int fc_display_create_device(FcDisplayCall call,void *context) {
    return !call(context,FC_DISPLAY_FIRST) || !call(context,FC_DISPLAY_RETRY);
}

/* Preserve the final method result separately from the legacy caller's
   status. Lock and Flip interpret identical results differently. */
static inline FcDisplayAttempt fc_display_attempt(FcDisplayCall call,void *context) {
    uint32_t result=call(context,FC_DISPLAY_FIRST);
    if (result!=FC_DISPLAY_LOST) return (FcDisplayAttempt){FC_DISPLAY_FIRST,result};
    result=call(context,FC_DISPLAY_RESTORE);
    if (result) return (FcDisplayAttempt){FC_DISPLAY_RESTORE,result};
    return (FcDisplayAttempt){FC_DISPLAY_RETRY,call(context,FC_DISPLAY_RETRY)};
}

/* Initial Lock success publishes pitch and pixels. Neither retry outcome
   publishes them. A failed restore or retry reports zero on the front
   surface only. A successful retry still reports 15 on both surfaces. */
typedef struct {
    unsigned code;
    int publish;
} FcDisplayLock;
static inline FcDisplayLock fc_display_lock(int front,FcDisplayCall call,void *context) {
    FcDisplayAttempt attempt=fc_display_attempt(call,context);
    if (attempt.step==FC_DISPLAY_FIRST && !attempt.result)
        return (FcDisplayLock){FC_DISPLAY_OK,1};
    if (front && attempt.step!=FC_DISPLAY_FIRST && attempt.result)
        return (FcDisplayLock){FC_DISPLAY_OK,0};
    return (FcDisplayLock){FC_DISPLAY_ERROR,0};
}
static inline uint32_t fc_display_lock_flags(int front) {
    enum { wait=1,write_only=0x20 };
    return front?wait|write_only:wait;
}

/* Flip treats even an ordinary first-call error as presented. After
   surface loss, both restore and retry must succeed. */
static inline int fc_display_flip(FcDisplayCall call,void *context) {
    FcDisplayAttempt attempt=fc_display_attempt(call,context);
    return attempt.step==FC_DISPLAY_FIRST || !attempt.result;
}

/* Back owns the source. Front owns the destination. A front lock
   failure releases just the back, using a distinct call site. Once
   both locks succeed, even an empty rectangle counts as a copy.
   Neither unlock result changes that decision. */
typedef enum {
    FC_DISPLAY_LOCK_BACK, FC_DISPLAY_LOCK_FRONT, FC_DISPLAY_COPY_RECT,
    FC_DISPLAY_UNLOCK_FRONT, FC_DISPLAY_UNLOCK_BACK, FC_DISPLAY_ABORT_BACK
} FcDisplayCopyStep;
typedef uint32_t (*FcDisplayCopyCall)(void *context,FcDisplayCopyStep step);

static inline int fc_display_copy(FcDisplayCopyCall call,void *context) {
    if (call(context,FC_DISPLAY_LOCK_BACK)) return 0;
    if (call(context,FC_DISPLAY_LOCK_FRONT)) {
        call(context,FC_DISPLAY_ABORT_BACK);
        return 0;
    }
    call(context,FC_DISPLAY_COPY_RECT);
    call(context,FC_DISPLAY_UNLOCK_FRONT);
    call(context,FC_DISPLAY_UNLOCK_BACK);
    return 1;
}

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

/* ShowCursor uses a signed counter. Allow the initial call and up to
   25 more attempts to cross zero. */
enum { FC_DISPLAY_CURSOR_RETRIES=25 };
static inline int fc_display_cursor_visible(uint32_t count) {
    return !fc_display_less(count,0);
}
#endif
