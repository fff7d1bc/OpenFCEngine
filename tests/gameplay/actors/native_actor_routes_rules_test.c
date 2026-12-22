/* The route and its selector are separately observable. In particular,
   an unclassified center event still runs the common actor method. */
#include "gameplay/actors/native_actorsvc.h"
#include "gameplay/weapons/native_dispatchsvc.h"
#include <assert.h>
#include <stdio.h>

static void check_center(uint32_t method) {
    FcCenterRoute r=fc_center_route(method);
    if (method==0 || method>14) {
        assert(r.action==FC_CENTER_COMMON && r.selector==FC_CENTER_UNCLASSIFIED);
        return;
    }
    if (method==1) assert(r.action==FC_CENTER_SIZE && r.selector==0);
    else if (method==2) assert(r.action==FC_CENTER_INIT && r.selector==1);
    else if (method==5) assert(r.action==FC_CENTER_RELEASE && r.selector==3);
    else if (method==6) assert(r.action==FC_CENTER_TICK && r.selector==4);
    else if ((method>=7 && method<=9) || method==12)
        assert(r.action==FC_CENTER_COMMON && r.selector==7);
    else {
        assert(r.action==FC_CENTER_EMPTY);
        assert(r.selector==(method<5?2:method<12?5:6));
    }
}

static void check_shot(uint8_t kind) {
    FcShotRoute r=fc_actor_shot_route(kind);
    if (kind==0 || kind>21) {
        assert(r.aim==FC_SHOT_SPREAD && r.selector==FC_SHOT_UNCLASSIFIED);
        return;
    }
    if (kind<=8) assert(r.selector==kind-1);
    else if (kind<15) assert(r.selector==8);
    else if (kind<=16) assert(r.selector==12);
    else if (kind<20) assert(r.selector==9);
    else assert(r.selector==kind-10);

    switch (kind) {
    case 2: assert(r.aim==FC_SHOT_LEAD); break;
    case 4: case 20: assert(r.aim==FC_SHOT_SPLIT); break;
    case 5: assert(r.aim==FC_SHOT_SHELL_BURST); break;
    case 6: assert(r.aim==FC_SHOT_SPAWN_SEVEN); break;
    case 7: assert(r.aim==FC_SHOT_FORWARD); break;
    case 8: assert(r.aim==FC_SHOT_MOVING_MINE); break;
    case 15: case 16: assert(r.aim==FC_SHOT_REUSE_DIRECTION); break;
    default: assert(r.aim==FC_SHOT_TARGET); break;
    }
}

int main(void) {
    for (uint32_t method=0;method<=UINT16_MAX;method++) {
        check_center(method);
        check_center(method|0x10000u);
        check_center(method|0x80000000u);
        check_center(method|0xffff0000u);
    }
    for (unsigned kind=0;kind<=UINT8_MAX;kind++) check_shot((uint8_t)kind);
    puts("262144 activation center messages and all 256 actor shot kinds");
}
