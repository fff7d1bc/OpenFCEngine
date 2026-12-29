/* The seven PC views, including the two restricted to camera regions. */
#include "gameplay/player/camera_options.h"
#include <assert.h>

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
    assert(fc_camera_start((fc_camera_options){4,1,0,3})==4);
    assert(fc_camera_start((fc_camera_options){FC_CAMERA_REMEMBER,16,1,6})==6);
}

int main(void) {
    check_inputs();
    return 0;
}
