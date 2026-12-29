/* Signed supply scaling for each mission ammunition option. */
#include <assert.h>
#include <limits.h>
#include "gameplay/weapons/native_weapon.h"

static void units(void) {
    for (int32_t v=INT16_MIN;v<=INT16_MAX;++v) {
        uint32_t magnitude=(uint32_t)(v<0?-v:v);
        int32_t sign=v<0?-1:1;
        for (int half=0;half<=1;++half) {
            unsigned bits=half?1:2;
            uint32_t round_up=v<0?(1u<<bits)-1:0;
            unsigned option=half?FC_AMMO_HALF:FC_AMMO_QUARTER;
            FcSupplyScale s=fc_supply_scale((uint32_t)v,option);
            assert((int32_t)s.increment==sign*(int32_t)((magnitude+round_up)>>bits));
        }
    }
    assert((int32_t)fc_supply_scale(INT32_MIN,FC_AMMO_HALF).increment==INT32_MIN/2);
    assert((int32_t)fc_supply_scale(INT32_MAX,FC_AMMO_QUARTER).increment==INT32_MAX/4);
}

int main(void) {
    units();
    return 0;
}
