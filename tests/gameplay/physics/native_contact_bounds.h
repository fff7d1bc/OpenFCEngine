/* The recent contacts ring shared with the actor scheduler. */
#ifndef FC_NATIVE_CONTACT_BOUNDS_H
#define FC_NATIVE_CONTACT_BOUNDS_H
#include "math/native_integer.h"

enum { FC_CONTACT_SLOTS=8 };
typedef struct { uint8_t slot, next; } FcContactInsert;
static inline FcContactInsert fc_contact_insert(uint8_t cursor) {
    return (FcContactInsert){cursor%FC_CONTACT_SLOTS,(uint8_t)(cursor+1)};
}
#endif
