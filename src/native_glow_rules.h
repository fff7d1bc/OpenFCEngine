#ifndef FC_NATIVE_GLOW_RULES_H
#define FC_NATIVE_GLOW_RULES_H
#include <stdint.h>

/* The five command outcomes also identify the branches observed by the
   effect dispatcher. A saved start can resume partway through its work. */
enum FcGlowAction {
    FC_GLOW_START=0, FC_GLOW_IGNORE=1, FC_GLOW_ACCEPT=2,
    FC_GLOW_RELEASE=3, FC_GLOW_RELAY=4,
    FC_GLOW_RESUME_TRANSFORM
};
enum { FC_GLOW_RELEASE_COMMAND=10 };

/* Commands 1 and 6 reply locally with zero and one respectively.
   The shared effect handler receives all unrecognized commands. */
static inline enum FcGlowAction fc_glow_action(uint32_t command) {
    if (command<=1) return command==0 ? FC_GLOW_START : FC_GLOW_IGNORE;
    if (command==6) return FC_GLOW_ACCEPT;
    if (command==FC_GLOW_RELEASE_COMMAND) return FC_GLOW_RELEASE;
    return FC_GLOW_RELAY;
}
#endif
