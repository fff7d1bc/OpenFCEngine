#ifndef FC_RECORDS_H
#define FC_RECORDS_H
#include "game_memory.h"
#include <string.h>

/* Record fields can straddle word and page boundaries. The supported
   hosts share the files' little-endian byte order. memcpy also handles
   unaligned fields and overlapping interpretations of the same bytes. */
static inline uint8_t fc_get_u8(uint32_t key) {
    return *(const uint8_t *)fc_game_pointer(key);
}
static inline uint16_t fc_get_u16(uint32_t key) {
    uint16_t value;
    memcpy(&value,fc_game_pointer(key),sizeof value);
    return value;
}
static inline uint32_t fc_get_u32(uint32_t key) {
    uint32_t value;
    memcpy(&value,fc_game_pointer(key),sizeof value);
    return value;
}
static inline void fc_set_u8(uint32_t key,uint8_t value) {
    *(uint8_t *)fc_game_pointer(key)=value;
}
static inline void fc_set_u16(uint32_t key,uint16_t value) {
    memcpy(fc_game_pointer(key),&value,sizeof value);
}
static inline void fc_set_u32(uint32_t key,uint32_t value) {
    memcpy(fc_game_pointer(key),&value,sizeof value);
}
#endif
