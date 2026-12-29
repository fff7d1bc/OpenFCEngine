/* Plain-C checks. No PC records, callbacks, fixtures or game data. */
#include <assert.h>
#include <limits.h>
#include "gameplay/weapons/native_weapon.h"

static void starting_ammo_and_capacity(void) {
    /* A stock definition with different initial and refill quantities. */
    assert(fc_supply_scale(145,1).scaled==181);
    assert(fc_supply_scale(0,1).scaled==0);
    assert(fc_supply_scale(15,1).scaled==18);
    for (int32_t n=INT16_MIN;n<=INT16_MAX;n++) {
        int32_t quarter=(n-(n<0?3:0))/4;
        int32_t half=(n-(n<0?1:0))/2;
        const int32_t expected[]={n,n+quarter,n+half,9999,n};
        for (unsigned option=0;option<5;option++) {
            FcSupplyScale s=fc_supply_scale((uint32_t)n,option);
            assert((int32_t)s.scaled==expected[option]);
            assert((int32_t)s.increment==(option==1?quarter:option==2?half:0));
        }
    }
    FcSupplyScale high=fc_supply_scale(30000,2);
    assert(high.scaled==45000 && (int16_t)high.scaled==-20536);
}

static void display(void) {
    assert(fc_ready_bank(0)==FC_AMMO_PRIMARY);
    assert(fc_ready_bank(-1)==FC_AMMO_PRIMARY);
    assert(fc_ready_bank(1)==FC_AMMO_BOOST);
    assert(fc_counter_bank(0)==FC_AMMO_PRIMARY);
    assert(fc_counter_bank(2)==FC_AMMO_BOOST);
    assert(fc_boost_icon(0,1) && fc_boost_icon(2,0) && !fc_boost_icon(0,0));
}

int main(void) {
    starting_ammo_and_capacity();
    display();
    return 0;
}
