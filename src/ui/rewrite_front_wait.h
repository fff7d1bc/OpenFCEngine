/* Only the Windows player owns a running wall clock. The host contracts
   supply their own time samples and never wait for an actual timer. */
#ifndef FC_REWRITE_FRONT_WAIT_H
#define FC_REWRITE_FRONT_WAIT_H
#include "native_menu_clock.h"
#include "platform/records.h"

enum { PC_ROW_REMAINING_MS=0x4876a8 };

#if defined(FC_DESKTOP_PLAYER)
void fc_wait_frontend(void);
int fc_opening_begin(void);
int fc_opening_pressed(void);
void fc_opening_end(void);
static inline uint32_t fc_preview_remaining_ms(void) { return fc_get_u32(PC_ROW_REMAINING_MS); }
#else
static inline void fc_wait_frontend(void) {}
static inline int fc_opening_begin(void) { return 0; }
static inline int fc_opening_pressed(void) { return 0; }
static inline void fc_opening_end(void) {}
static inline uint32_t fc_preview_remaining_ms(void) { return 0; }
#endif
#endif
