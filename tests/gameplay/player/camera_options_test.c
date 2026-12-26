/* The seven PC views, including the two restricted to camera regions. */
#include "gameplay/player/camera_options.h"
#include <assert.h>

static fc_camera_options players[2];

fc_camera_options fc_camera_get(unsigned player) {
    assert(player<2);
    return players[player];
}

static void check_defaults(fc_camera_options options) {
    assert(fc_camera_valid(options));
    assert(options.start==0 && options.cycle==127 && options.allow_mission==1 && options.last==0);
}

static void check_inputs(void) {
    check_defaults(fc_camera_defaults());
    for (unsigned n=0;n<=UINT8_MAX;n++) {
        assert(fc_camera_valid((fc_camera_options){n,1,1,0})==(n<=7));
        assert(fc_camera_valid((fc_camera_options){0,n,1,0})==(n>0 && n<128));
        assert(fc_camera_valid((fc_camera_options){0,1,n,0})==(n<=1));
        assert(fc_camera_valid((fc_camera_options){0,1,1,n})==(n<7));
    }
    players[0]=(fc_camera_options){4,1,0,3};
    players[1]=(fc_camera_options){FC_CAMERA_REMEMBER,16,1,6};
    assert(fc_camera_start(fc_camera_for_player(0))==4);
    assert(fc_camera_start(fc_camera_for_player(1))==6);
    players[0].cycle=0;
    check_defaults(fc_camera_for_player(0));
    check_defaults(fc_camera_for_player(2));
    check_defaults(fc_camera_for_player(UINT32_MAX));
}

static void check_cycles(void) {
    /* Compare every mask against its ascending list, starting both
       inside and outside that list, as after a mission request. */
    for (unsigned mask=1;mask<128;mask++) {
        fc_camera_options options={0,mask,1,0};
        unsigned list[7],count=0;
        for (unsigned mode=0;mode<7;mode++)
            if (mask&(1u<<mode)) list[count++]=mode;
        unsigned ordinary=list[0]<5 ? list[0] : 0;
        assert(fc_camera_outside(options)==ordinary);
        for (unsigned mode=0;mode<7;mode++) {
            unsigned index=0;
            while (index<count && list[index]<=mode) index++;
            unsigned next=fc_camera_next(options,mode);
            assert(next==list[index%count]);
            if (next>=5) assert(fc_camera_outside(options)==ordinary);
        }
    }
}

int main(void) {
    check_inputs();
    check_cycles();
    return 0;
}
