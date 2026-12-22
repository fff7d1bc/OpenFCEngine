#include "rendering/effects/native_glow_rules.h"
#include <assert.h>

int main(void) {
    assert(fc_glow_action(0)==FC_GLOW_START);
    assert(fc_glow_action(1)==FC_GLOW_IGNORE);
    assert(fc_glow_action(6)==FC_GLOW_ACCEPT);
    assert(fc_glow_action(10)==FC_GLOW_RELEASE);
    for (uint32_t command=2;command<=UINT16_MAX;command++) {
        if (command!=6 && command!=10)
            assert(fc_glow_action(command)==FC_GLOW_RELAY);
    }
    /* A high word must not turn a forwarded command into a local one. */
    for (uint32_t command=0;command<=10;command++) {
        assert(fc_glow_action(0x10000u+command)==FC_GLOW_RELAY);
        assert(fc_glow_action(0x80000000u+command)==FC_GLOW_RELAY);
    }
    assert(fc_glow_action(UINT32_MAX)==FC_GLOW_RELAY);
    return 0;
}
