#ifndef FC_LOCAL_PLAY_H
#define FC_LOCAL_PLAY_H
#include "rewrite_menu_layout.h"
#include <stdint.h>
#include <string.h>

/* A negative role selects local play for both one and two controllers.
   Only the Mode selector determines whether a second player joins. */
enum { FC_LOCAL_ROLE=0x511fa0, FC_LOCAL_NAMES=0x512000, FC_LOCAL_LABELS=0x48706c };
static inline void fc_local_names(void *destination,const void *labels) {
    char *names=destination;
    const char *text=labels;
    memcpy(names,text+8,8);
    memcpy(names+31,text,8);
}

static inline uint32_t fc_local_page(unsigned campaign,unsigned players) {
    if (campaign) return players==1?PC_MENU_CW_SOLO:PC_MENU_CW_TWO;
    return players==1?PC_MENU_PA_SOLO:PC_MENU_PA_TWO;
}

/* The notice animation wraps the product before converting to ticks. */
static inline uint32_t fc_notice_ticks(uint32_t milliseconds) {
    return (60u*milliseconds)/1000u;
}

#endif
