/* Mission script variables. Refresh the target bank before each store.
 * A write to a binding or the random ring can affect the next operation. */
#ifndef FC_NATIVE_INITIAL_H
#define FC_NATIVE_INITIAL_H
#include <stdint.h>

typedef enum { FC_INITIAL_GLOBAL, FC_INITIAL_SAMPLE, FC_INITIAL_USER, FC_INITIAL_TIMER } FcInitialBank;
typedef struct {
    uint32_t (*draw)(unsigned ordinal);
    void (*set)(FcInitialBank bank,unsigned index,uint32_t value);
    void (*bind)(void);
    void (*inhibit)(uint8_t value);
} FcMissionStartup;

void fc_initialize_mission(const FcMissionStartup *state);
#endif
