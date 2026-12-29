#ifndef FC_MISSION_SLOTS_H
#define FC_MISSION_SLOTS_H
#include "native_progression.h"
#include <stddef.h>
#include <string.h>
#ifndef _WIN32
#include <strings.h>
#endif

const char *fc_slot_file(int campaign,unsigned index);
/* The second airport visit inherits state from the first. It is valid
   as a continuation, never as the entry point of a replay. */
static inline int fc_archive_requires_previous(const char *name){
    return !strcasecmp(name,"Lax2");
}
int fc_stock_matches(const char *archive,const char *sha);
#endif
