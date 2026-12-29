#ifndef FC_TEST_PROP_QUERIES_H
#define FC_TEST_PROP_QUERIES_H
#include <stdint.h>

/* EX_EDIT_PROP takes a prop number, one of these commands and a value.
   A zero value removes the prop, pauses animation or hides it respectively. */
enum { FC_PROP_LIFETIME=25, FC_PROP_ANIMATION_RATE=26, FC_PROP_VISIBILITY=27 };
enum {
    FC_PROP_REFLECT=0x04, FC_PROP_PAUSED=0x08, FC_PROP_HIDDEN=0x10,
    FC_PROP_COUNTDOWN=0x20, FC_PROP_HAS_SOUND=0x40, FC_PROP_SWING=0x80,
    FC_PROP_HZ=300
};

/* Observe a wreck request in the factory, or create a prop through
   the actual grid with an explicit duration and optional pose. */
void fc_test_wreck_prop(int (*capture)(uint32_t,uint32_t,uint32_t,uint32_t));
int fc_test_create_prop(uint32_t definition,uint32_t model,uint32_t duration,uint32_t pose);
#endif
