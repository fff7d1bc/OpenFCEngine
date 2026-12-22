#ifndef FC_REPLAY_NOTE_H
#define FC_REPLAY_NOTE_H
#include <stdio.h>
#include <string.h>

/* Optional v1 E observation. Lowercase hex keeps the existing token grammar
   and prevents notes from introducing fields, newlines or panel controls. */
enum { FC_REPLAY_NOTE_MAX=100 };
static inline int fc_replay_note_char(int c){
    return (c>='A' && c<='Z') || (c>='0' && c<='9') ||
           (c>0 && c<128 && strchr(" -.:?/!,<>'%+_|",c)!=NULL);
}

static inline int fc_replay_hex(int c){
    if(c>='0' && c<='9')return c-'0';
    if(c>='a' && c<='f')return c-'a'+10;
    return -1;
}

/* Return 1 for a canonical bookmark on this tick, 0 for an unrelated
   observation, -1 for a malformed bookmark. Pass NULL to validate only. */
static inline int fc_replay_decode_bookmark(const char *fields,unsigned tick,
                                           char text[FC_REPLAY_NOTE_MAX+1]){
    if(!strstr(fields," kind=bookmark"))return 0;
    char prefix[48];
    int n=snprintf(prefix,sizeof prefix,"tick=%u kind=bookmark",tick);
    if(n<=0 || (size_t)n>=sizeof prefix || strncmp(fields,prefix,(size_t)n))return -1;
    const char *p=fields+n;
    unsigned count=0;
    if(*p){
        if(strncmp(p," text=",6) || !p[6])return -1;
        p+=6;
        for(;*p;p+=2){
            int hi=fc_replay_hex(p[0]),lo=fc_replay_hex(p[1]);
            if(hi<0 || lo<0 || count==FC_REPLAY_NOTE_MAX)return -1;
            int c=hi*16+lo;
            if(!fc_replay_note_char(c))return -1;
            if(text)text[count]=(char)c;
            ++count;
        }
    }
    if(text)text[count]=0;
    return 1;
}
#endif
