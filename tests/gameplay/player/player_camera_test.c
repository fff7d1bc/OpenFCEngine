/* Synthetic camera tables, live player actions and ordered mission commands. */
#include "gameplay/player/player_setup.h"
#include "gameplay/player/camera_options.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/missions/native_region.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "input/native_action.h"
#include "platform/records.h"
#include "rendering/view/camera.h"
#include "rendering/view/rewrite_view_layout.h"
#include "core/startup/native_initial_geometry.h"
#include <assert.h>

enum { ACTOR=0x500000, STATE=0x500200, SPAWN=0x500600, REGION=0x500800,
       CAMERA=0x500a00, SESSION=0x500c00 };
static fc_camera_options players[2];
static unsigned remembered[2],rays,reverse,random_draws;

fc_camera_options fc_camera_get(unsigned player) {
    assert(player<2);
    return players[player];
}
void fc_camera_remember(unsigned player,unsigned mode) {
    assert(player<2 && mode<7 && players[player].start==FC_CAMERA_REMEMBER);
    players[player].last=mode;
    remembered[player]++;
}
void fc_reset_meter(uint32_t meter) { assert(meter==pc_player_meter(STATE,0)); }
uint32_t fc_create_camera(void) {
    fc_set_u32(0x4a1d44,CAMERA);
    fc_set_u32(CAMERA+136,2);
    return 2;
}
uint32_t fc_random_primary(void) { return ++random_draws; }
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(!normal && !material && !support && point[1]==42);
    return 0;
}
uint32_t fc_cast_ray(const void *start,const void *end,void *hit,void *height,uint32_t mode) {
    assert(start && end && !height && mode==1);
    rays++;
    if (hit) memcpy(hit,end,12);
    else { reverse++; assert(!memcmp(start,end,12)); }
    return 0x8000;
}

static void spawn(unsigned player,unsigned expected,unsigned angle,unsigned heading) {
    memset(fc_game_pointer(STATE),0,PC_PLAYER_BYTES);
    fc_set_u8(STATE+PC_PLAYER_INDEX,player);
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,STATE);
    fc_set_u16(SPAWN+0x24,256);
    fc_set_u32(SPAWN+12,42);
    fc_player_spawn(SPAWN,ACTOR);
    assert(fc_get_u8(STATE+0xa4)==expected && fc_get_u16(STATE+0xae)==900);
    assert(fc_get_u32(PC_VIEW)==CAMERA && fc_get_u32(CAMERA+28)==angle);
    assert(fc_get_u32(CAMERA+32)==heading && !fc_get_u32(ACTOR+PC_ACTOR_Y));
    for (unsigned i=0;i<3;i++)
        assert(fc_get_u8(pc_weapon_id(STATE,i))==(player<2?player*3+i+5:0));
}

static unsigned update(int down) {
    fc_set_u32(STATE+PC_PLAYER_ACTIONS,down?FC_INPUT_CAMERA:0);
    fc_set_u32(PC_VIEW,0);
    fc_update_camera(ACTOR,16,2);
    assert(!fc_get_u32(PC_VIEW));
    return fc_get_u8(STATE+0xa4);
}
static unsigned press(void) {
    update(0);
    update(0);
    return update(1);
}

static void mission(unsigned request,unsigned expected,int applied) {
    fc_set_u16(ACTOR+12,97+(request<<8));
    fc_set_u16(ACTOR+14,96+(2<<8));
    fc_set_u16(ACTOR+16,123);
    fc_set_u16(ACTOR+18,0);
    fc_set_u16(STATE+0xd0,0);
    fc_set_u8(STATE+0xa6,2);
    fc_set_u8(STATE+0xa7,2);
    fc_set_u16(STATE+0xaa,99);
    fc_set_u16(STATE+0xae,77);
    fc_player_requests(ACTOR);
    assert(fc_get_u16(ACTOR+12)==123 && !fc_get_u8(ACTOR+14));
    assert(fc_get_u16(STATE+0xd0)==256 && fc_get_u8(STATE+0xa4)==expected);
    assert(fc_get_u8(STATE+0xa6)==(applied?1:2) && fc_get_u8(STATE+0xa7)==(applied?1:2));
    assert(fc_get_u16(STATE+0xaa)==(applied?0:99) && fc_get_u16(STATE+0xae)==(applied?900:77));
}

int main(void) {
    unsigned char *world=fc_game_storage_begin();
    assert(world);
    fc_geo_math(world);
    fc_geo_views(world);
    fc_set_u32(PC_SESSION,SESSION);
    fc_set_u32(PC_PHASE,FC_PHASE_PLAY);
    fc_set_u8(REGION+PC_REGION_FLAGS,FC_REGION_CAMERA);
    for (unsigned side=0;side<2;side++) for (unsigned i=0;i<3;i++)
        fc_set_u32(SESSION+pc_session_weapon_offset(side,i),0x100+side*3+i+5);

    players[0]=players[1]=fc_camera_defaults();
    spawn(0,0,330,256);
    for (unsigned i=1;i<=4;i++) assert(press()==i);
    assert(press()==0);
    fc_set_u32(PC_REGION_HEAD,REGION);
    mission(5,5,1);
    assert(update(0)==5 && press()==6 && press()==0);
    mission(8,8,1); /* Preserve nonstandard script bytes at the inbox boundary. */
    assert(!remembered[0]);

    players[0]=(fc_camera_options){4,1<<4,0,0};
    spawn(0,4,430,256);
    mission(5,4,0);
    assert(press()==4 && !remembered[0]);

    players[1]=(fc_camera_options){FC_CAMERA_REMEMBER,(1<<2)|(1<<4)|(1<<5),1,2};
    spawn(1,2,330,0u-1024);
    fc_set_u8(STATE+0x310,1);
    assert(press()==2 && !remembered[1]);
    fc_set_u8(STATE+0x310,0);
    assert(press()==4 && update(1)==4 && remembered[1]==1 && players[1].last==4);
    mission(6,6,1);
    assert(update(0)==6 && players[1].last==4);
    fc_set_u32(PC_REGION_HEAD,0);
    assert(update(0)==2 && remembered[1]==1 && players[1].last==4);
    spawn(1,4,430,256);
    assert(press()==2 && remembered[1]==2 && players[1].last==2);

    players[1]=(fc_camera_options){FC_CAMERA_REMEMBER,1<<5,1,5};
    spawn(1,5,330,256);
    assert(update(0)==0 && press()==0 && players[1].last==5);
    mission(4,4,1);
    assert(press()==0 && players[1].last==5 && remembered[1]==2);
    fc_set_u32(PC_REGION_HEAD,REGION);
    assert(press()==5 && players[1].last==5);
    fc_set_u32(PC_REGION_HEAD,0);
    assert(update(0)==0 && players[1].last==5 && !remembered[0]);

    /* The results board samples the same button to dismiss the score.
       Preserve its input latch and leave the next starting view alone. */
    players[0]=(fc_camera_options){FC_CAMERA_REMEMBER,FC_CAMERA_ALL,1,0};
    spawn(0,0,330,256);
    fc_set_u32(PC_PHASE,FC_PHASE_BOARD);
    assert(press()==1 && fc_get_u32(STATE+0x48)==0);
    assert(players[0].last==0 && !remembered[0]);
    fc_set_u32(PC_PHASE,FC_PHASE_PLAY);

    /* A player can confirm the view a mission just chose. With Sky alone
       on the button the selection is intentional even though it looks the same. */
    players[0]=(fc_camera_options){FC_CAMERA_REMEMBER,1<<4,1,0};
    spawn(0,0,330,256);
    mission(4,4,1);
    assert(update(0)==4 && players[0].last==0);
    assert(press()==4 && players[0].last==4 && remembered[0]==1);
    assert(update(1)==4 && remembered[0]==1);
    spawn(0,4,430,256);

    spawn(255,0,330,256);
    assert(press()==1);
    assert(rays>0 && 2*reverse==rays && random_draws>0);
    fc_game_storage_end();
    return 0;
}
