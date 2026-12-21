#include "native_initial.h"

void fc_initialize_mission(const FcMissionStartup *state) {
    for (unsigned i=0;i<4;i++) state->set(FC_INITIAL_GLOBAL,6+i,state->draw(i)%1000);
    for (unsigned i=0;i<32;i++) state->set(FC_INITIAL_SAMPLE,i,state->draw(4+i)%1000);
    for (unsigned i=0;i<100;i++) state->set(FC_INITIAL_USER,i,0);
    for (unsigned i=0;i<32;i++) state->set(FC_INITIAL_TIMER,i,(uint32_t)-10);
    state->bind();
    state->inhibit(0);
}
