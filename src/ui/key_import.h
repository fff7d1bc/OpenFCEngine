#ifndef FC_KEY_IMPORT_H
#define FC_KEY_IMPORT_H

#include <stdint.h>
#include <string.h>

/* Disk layouts contain 14 rows per player. Each fallback preset also
   supplies a reserved pair, which is not an action or a file row. */
enum { FC_KEY_ROWS=14, FC_KEY_CHUNK=80 };
typedef struct { uint32_t type,code; } fc_key_binding;
static const uint8_t fc_preview_keys[FC_KEY_ROWS]={
    0x26,0x28,0x27,0x25,'Z','A','C',0x20,0x09,'E','Q','W','X','S'
};
typedef enum {
    FC_KEYS_LOADED, FC_KEYS_MISSING, FC_KEYS_EMPTY, FC_KEYS_ABSENT,
    FC_KEYS_INCOMPLETE, FC_KEYS_INVALID, FC_KEYS_READ_ERROR
} fc_key_source;

/* Desktop players, including --probe, import each set independently.
   Differential fixtures and traced PC comparisons keep their original
   loader and its observable child calls. */
#if defined(FC_DESKTOP_PLAYER)
#define FC_KEY_IMPORT 1
extern fc_key_source fc_key_sources[2];
#else
#define FC_KEY_IMPORT 0
#endif

/* The game's name tables include punctuation and a single literal space.
   The PC writer also emits single uppercase letters and digits. Treat an
   unknown name as an error instead of silently assigning its first byte. */
typedef int (*fc_key_lookup)(unsigned type,const char *name,uint32_t *code);
static inline int fc_parse_key(const char *text,fc_key_lookup lookup,fc_key_binding *key){
    if(!strncmp(text,"Keyboard: ",10))key->type=0;
    else if(!strncmp(text,"Joystick: ",10))key->type=1;
    else return 0;
    const char *name=text+10;
    if(!*name)return 0;
    unsigned c=(unsigned char)*name;
    if(!key->type && !name[1] && ((c>='A' && c<='Z') || (c>='0' && c<='9'))){
        key->code=c;
        return 1;
    }
    return lookup(key->type,name,&key->code);
}

typedef struct {
    fc_key_binding keys[FC_KEY_ROWS];
    unsigned rows;
    int invalid,continued;
} fc_key_set;

/* Pass one successful fgets-style read at a time. Prefill the buffer
   with nonzero bytes before reading, so the final terminator can be
   located even in a malformed row containing a NUL. Consume a long row
   through its newline before counting the next physical row. */
static inline void fc_key_chunk(fc_key_set *set,char line[FC_KEY_CHUNK],fc_key_lookup lookup){
    unsigned n=FC_KEY_CHUNK;
    while(n && line[n-1])--n;
    if(n)--n;
    int newline=n && line[n-1]=='\n';
    if(!newline && n==FC_KEY_CHUNK-1){
        set->invalid=set->continued=1;
        return;
    }
    if(newline)--n;
    if(n && line[n-1]=='\r')--n;
    line[n]=0;
    if(set->continued || memchr(line,0,n) || !fc_parse_key(line,lookup,&set->keys[set->rows]))
        set->invalid=1;
    set->continued=0;
    ++set->rows;
}

static inline fc_key_source fc_key_result(const fc_key_set *set,unsigned player){
    if(set->invalid)return FC_KEYS_INVALID;
    if(!set->rows)return player?FC_KEYS_ABSENT:FC_KEYS_EMPTY;
    return set->rows==FC_KEY_ROWS?FC_KEYS_LOADED:FC_KEYS_INCOMPLETE;
}

#endif
