#include <assert.h>
#include "gameplay/combat/native_health.h"
#include "gameplay/actors/rewrite_actor_layout.h"

static void check_meter(void) {
    assert(pc_player_meter(500,0)==584 && pc_player_meter(500,1)==604);
    assert(pc_player_meter(0,UINT32_MAX)==64);
}

static void check_injury_bands(void) {
    /* Zero alone does not trigger a death callback. Both the active
       pass and the terminal clip path test the sign of a halfword. */
    for (unsigned hp=0;hp<=UINT16_MAX;hp++)
        assert(fc_actor_dying((uint16_t)hp)==(hp>=32768));

    /* Check both neighbors and equality at every actor threshold.
       Compare by cross multiplication, including collapsed bands. */
    for (int maximum=INT16_MIN;maximum<=INT16_MAX;maximum++) {
        int limits[3];
        for (int i=0;i<3;i++) {
            int amount=(i+1)*maximum;
            limits[i]=amount/4-(amount%4<0);
        }
        for (int i=0;i<3;i++)
        for (int hp=limits[i]-1;hp<=limits[i]+1;hp++) {
            unsigned band=4*hp<=maximum?0:2*(hp+1)<=maximum?1:4*(hp+1)<=3*maximum?2:3;
            FcHealthReading reading=fc_health_band(hp,maximum);
            assert(reading.band==band && reading.threshold==limits[band<2?band:2]);
        }
    }

    /* Direct calls have signed word arguments. Tripling the maximum
       can cross either end of the range before division by four. */
    assert(fc_health_band(0x1ffffffe,0x2aaaaaaa).band==FC_HEALTH_BAND_HIGH);
    FcHealthReading wrapped=fc_health_band(0x1ffffffe,0x2aaaaaab);
    assert(wrapped.band==FC_HEALTH_BAND_CLEAR && wrapped.threshold==-0x20000000);
    wrapped=fc_health_band(0,-0x40000000);
    assert(wrapped.band==FC_HEALTH_BAND_HIGH && wrapped.threshold==0x10000000);
    assert(fc_health_band(INT32_MIN,INT32_MIN).band==FC_HEALTH_BAND_CRITICAL);
    assert(fc_health_band(INT32_MAX,INT32_MAX).band==FC_HEALTH_BAND_CLEAR);

    for (unsigned before=0;before<4;before++)
    for (unsigned after=0;after<4;after++) {
        assert(!fc_injury_requested(0,before,after));
        assert(fc_injury_requested(0x80000000u,before,after)==(before!=after));
    }
    assert(fc_injury_requested(1,0x10002,2));
    assert(FC_ACTOR_INJURY_PENDING==0x4000);
}

static void check_display(void) {
}

int main(void) {
    check_meter();
    check_injury_bands();
    check_display();
}
