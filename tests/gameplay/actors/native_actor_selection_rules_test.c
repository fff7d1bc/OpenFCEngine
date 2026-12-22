/* Range, capacity and periodic candidate decisions without PC registers. */
#include <assert.h>
#include "gameplay/actors/native_actor_selection.h"
#include "rendering/effects/native_generation.h"

static void capacities(void) {
    for (unsigned mode=0;mode<4;mode++)
        for (unsigned configured=0;configured<4;configured++) {
            assert(fc_selection_capacity(FC_ONE_CENTER,mode,configured)==
                   (mode==1?254:configured==2?300:200));
            assert(fc_selection_capacity(FC_TWO_CENTERS,mode,configured)==
                   (mode==1 || configured==2?254:200));
        }
    assert(!fc_roster_member(0) && !fc_active_identity(0));
    assert(fc_roster_member(1) && fc_active_identity(1));
    assert(fc_roster_member(0xffffffffu) && !fc_active_identity(0xffffffffu));
}

static void ranges(void) {
    for (int32_t x=-128;x<=128;x++)
        for (int32_t z=-128;z<=128;z++) {
            unsigned dx=x<0?-x:x,dz=z<0?-z:z;
            unsigned d=dx+dz-(dx<dz?dx:dz)/2;
            FcSelectionDistance dist=fc_selection_distance(x,z);
            assert(dist.distance==d && dist.depth_term==d-dx);
            assert(dist.depth_sign==(z<0?UINT32_MAX:0));
        }
    assert(fc_selection_near(0x21fff) && !fc_selection_near(0x22000));
    assert(fc_selection_near(UINT32_MAX) && fc_selection_closer(1,UINT32_MAX)==UINT32_MAX);
    assert(fc_selection_closer(55,56)==55 && fc_selection_closer(60,12)==12);
    uint32_t radius=FC_SELECTION_RADIUS;
    for (unsigned step=0;step<6;step++) {
        assert(radius==0x38000-step*0x4000);
        const uint32_t masks[]={0,0x22000000,0xffffffff,0x00400008,0x82600000};
        for (unsigned m=0;m<sizeof masks/sizeof *masks;m++) {
            uint32_t flags=masks[m];
            for (uint32_t d=radius-1;d<=radius+1;d++) {
                FcActorAdmission result=fc_select_actor(flags,d,radius);
                int admit=(flags&8) || d<radius;
                assert(result.selected==admit);
                assert(result.flags==(admit?((flags|0x20000000u)&0xfdffffffu):flags&0xdfffffffu));
            }
        }
        FcSelectionRetry r=fc_tighten_selection(radius);
        assert(r.restart==(step!=5));
        radius=r.radius;
    }
    assert(radius==0x20000);
    assert(fc_select_actor(0,0x80000000u,0).selected);
    assert(!fc_select_actor(0,1,UINT32_MAX).selected);
}

static void periodic(void) {
    FcSelectionTick tick=fc_selection_tick(100,101);
    assert(!tick.due && tick.deadline==101);
    tick=fc_selection_tick(100,100);
    assert(tick.due && tick.deadline==400);
    tick=fc_selection_tick(0x7fffffffu,0xfffffff0u);
    assert(tick.due && tick.deadline==0x8000012bu);
    tick=fc_selection_tick(0xfffffff0u,0);
    assert(!tick.due && !tick.deadline);
    for (unsigned c=0;c<256;c++) assert(fc_selection_candidate(c)==(c!=36));
    assert(fc_selection_script(1,0x100000));
    assert(!fc_selection_script(0,UINT32_MAX));
    assert(!fc_selection_script(1,0xffefffffu));
}

int main(void) {
    capacities();
    ranges();
    periodic();
    return 0;
}
