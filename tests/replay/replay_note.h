#ifndef FC_REPLAY_NOTE_H
#define FC_REPLAY_NOTE_H
#include <stdio.h>
#include <string.h>

/* Optional v1 E observation. Lowercase hex keeps the existing token grammar
   and prevents notes from introducing fields, newlines or panel controls. */
enum { FC_REPLAY_NOTE_MAX=256 };
static inline int fc_replay_note_char(int c){
    return (c>='A' && c<='Z') || (c>='0' && c<='9') ||
           (c>0 && c<128 && strchr(" -.:?/!,<>'%+_|",c)!=NULL);
}

#endif
