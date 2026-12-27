#ifndef FC_NATIVE_SCORE_H
#define FC_NATIVE_SCORE_H
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

/* The board borrows sixteen bytes. Either score panel has thirty-two.
   The original long values are signed 32-bit on every host. */
static inline void fc_score_number(char *out,int32_t value) {
    snprintf(out,16,"%" PRId32,value);
}
static inline void fc_score_clock(char *out,uint32_t ticks) {
    /* Add half a second before dividing. Preserve 32-bit wrap and
       division towards zero for both the minutes and the remainder. */
    int32_t seconds=(int32_t)(ticks+150u)/300;
    snprintf(out,16,"%02" PRId32 ":%02" PRId32,seconds/60,seconds%60);
}
static inline void fc_score_points(char *out,int32_t points) {
    snprintf(out,32,"%03" PRId32,points);
}
static inline void fc_score_pair(char *out,int32_t first,int32_t second) {
    snprintf(out,32,"%02" PRId32 "/%02" PRId32,first,second);
}
static inline void fc_score_captain(char *out,int32_t level) {
    snprintf(out,32,"L%02" PRId32,level);
}
static inline void fc_score_level(char *out,int32_t level) {
    /* A 12-byte title starts with "LEVEL ". Limit the suffix to its slot. */
    char digits[16];
    int n=snprintf(digits,sizeof digits,"%02" PRId32,level);
    if (n>=0 && n<6) memcpy(out,digits,(size_t)n+1);
}

/* The points array uses a signed byte index. The displayed side uses a
   later sample of the same byte and only distinguishes zero from nonzero. */
static inline int32_t fc_score_slot(uint8_t slot) {
    return slot<128?(int32_t)slot:(int32_t)slot-256;
}
typedef struct { int second,left; } FcScoreView;
static inline FcScoreView fc_score_view(uint8_t slot,uint8_t split) {
    return (FcScoreView){slot!=0,slot!=0 && split!=0};
}
static inline uint32_t fc_score_margin(uint32_t players,uint8_t split) {
    return players==2 && split?0:152;
}
static inline uint32_t fc_score_extra(int32_t points) {
    return points>999?6:0;
}

/* Panels use the 640 by 480 grid. Text, margin and extra width use the
   320 by 240 grid. On the right, widening keeps the outer edge fixed.
   The second split view keeps its left edge fixed. The first split
   view can have a negative text offset, held as a wrapped word. */
enum FcScoreLine {
    FC_SCORE_POINTS, FC_SCORE_PAIR, FC_SCORE_OTHER_POINTS, FC_SCORE_OTHER_PAIR
};
enum { FC_SCORE_POINTS_X=138, FC_SCORE_PAIR_X=130 };
typedef struct { uint32_t x,y,width,height,offset; } FcScorePanel;
typedef struct { uint32_t x,y; } FcScoreText;
static inline int fc_score_is_pair(enum FcScoreLine line) {
    return line==FC_SCORE_PAIR || line==FC_SCORE_OTHER_PAIR;
}
static inline FcScorePanel fc_score_panel(enum FcScoreLine line,int left,
                                         uint32_t margin,uint32_t extra) {
    int pair=fc_score_is_pair(line);
    uint32_t offset=pair?margin:margin-extra;
    uint32_t x=left?6:2*offset+(pair?254:270);
    return (FcScorePanel){x,4+24u*line,pair?60:44+2*extra,20,offset};
}
/* Use the offset still live after the panel draw. A pair can resume
   with just the margin and an already chosen ink. */
static inline FcScoreText fc_score_text(enum FcScoreLine line,int left,uint32_t offset) {
    uint32_t anchor=fc_score_is_pair(line)?FC_SCORE_PAIR_X:FC_SCORE_POINTS_X;
    return (FcScoreText){left?6:offset+anchor,2+12u*line};
}

/* The points threshold gates the clock read. Only the bright phase
   needs the two session totals. Add as words before comparing the sign. */
static inline int fc_score_can_flash(int32_t points) { return points>=30; }
static inline int fc_score_bright(uint8_t clock) { return (clock&128)!=0; }
typedef struct { uint32_t total; int active; } FcScoreFlash;
static inline FcScoreFlash fc_score_flash(uint32_t first,uint32_t second) {
    uint32_t total=first+second;
    return (FcScoreFlash){total,(int32_t)total<4};
}
enum { FC_SCORE_FIRST_INK=1, FC_SCORE_SECOND_INK=3, FC_SCORE_FLASH_INK=9 };
static inline uint32_t fc_score_ink(int second,int flash) {
    if (flash) return FC_SCORE_FLASH_INK;
    return second?FC_SCORE_SECOND_INK:FC_SCORE_FIRST_INK;
}

/* Single-player skips the shared-view checks. On a shared screen each
   slot has its own enable word. A negative slot reads neither one. */
enum FcScoreOpponent { FC_SCORE_CAPTAIN, FC_SCORE_SHARED, FC_SCORE_HIDDEN };
static inline enum FcScoreOpponent fc_score_opponent(uint32_t players,uint8_t split,int32_t side) {
    if (players==1) return FC_SCORE_CAPTAIN;
    return split || side<0?FC_SCORE_HIDDEN:FC_SCORE_SHARED;
}
enum FcScoreOption { FC_SCORE_NEITHER, FC_SCORE_OPTION_ONE, FC_SCORE_OPTION_TWO };
static inline enum FcScoreOption fc_score_option(uint8_t slot) {
    if (fc_score_slot(slot)<0) return FC_SCORE_NEITHER;
    return slot?FC_SCORE_OPTION_TWO:FC_SCORE_OPTION_ONE;
}
static inline int fc_score_enabled(int32_t option) { return option>0; }
/* Sample separately for points, default ink and the pair. The captain
   always uses the second set of values. */
static inline int fc_score_other_second(uint32_t players,uint8_t slot) {
    return players==1 || !slot;
}
#endif
