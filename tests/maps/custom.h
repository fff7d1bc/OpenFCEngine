#ifndef FC_CUSTOM_H
#define FC_CUSTOM_H
#include <stdint.h>
#include <stddef.h>

/* The mission loader sees one of its six PA archives. All player maps
   use the same compatible setup slot. Never change the stock path. */
enum { FC_CUSTOM_SLOT=4 };

int fc_custom_active(void);
void fc_custom_enter(void);
void fc_custom_leave(void);
int fc_custom_count(void);
int fc_custom_index(void);
const char *fc_custom_name(int index);
const char *fc_custom_prepare(void);
void fc_custom_release(void);
int fc_custom_replay(const char *archive,const char *sha,int tagged,uint32_t size_hint);
/* Return the local length of the matching file, or zero without a match. */
uint32_t fc_custom_find_name(const char *sha,char *out,size_t cap);
const char *fc_custom_digest(const char *archive);
#ifndef FC_DESKTOP_PLAYER
int fc_custom_open(void);
#endif

void fc_custom_result(void);
void fc_custom_focus(void);
#endif
