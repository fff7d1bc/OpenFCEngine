/* Runtime bits shared by actor setup and fire control. */
#ifndef FC_NATIVE_CADENCE_H
#define FC_NATIVE_CADENCE_H
#include <stdint.h>

enum {
    FC_CADENCE_ALTERNATE=0x20, FC_CADENCE_DISABLED=0x100,
    FC_CADENCE_NOTIFY_LOSS=0x8000, FC_CADENCE_FIRST_COMMAND=30
};
#endif
