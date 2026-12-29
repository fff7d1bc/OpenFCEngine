/* Synthetic camera tables, live player actions and ordered mission commands. */
#include "player_slots.h"
#include "player_fixture.h"
#include "gameplay/player/camera_options.h"
#include "gameplay/player/player_state.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/missions/native_progression.h"
#include "region_queries.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "input/native_action.h"
#include "platform/records.h"
#include "rendering/view/camera.h"
#include "resources/game_pool.h"
#include "camera_queries.h"
#include "terrain_queries.h"
#include "rendering/view/rewrite_view_layout.h"
#include "initial_world.h"
#include <assert.h>

enum { ACTOR=0x500000, STATE=0x500200, SPAWN=0x500600, REGION=0x500800,
       CAMERA=0x500a00, SESSION=0x500c00, GUIDE=0x500e00 };
static fc_camera_options players[2];
static unsigned remembered[2],rays,reverse,random_draws,blocked_rays;
static int obstructed;
static uint32_t camera_id=2;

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
uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {
    assert(bytes==148 && kind==2);
    return CAMERA;
}
uint32_t fc_random_primary(void) { return ++random_draws; }
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    assert(!normal && !material && !support && point[1]==42);
    return 0;
}
uint32_t fc_cast_ray(const void *start,const void *end,void *hit,void *height,uint32_t mode) {
    assert(start && end && !height && mode==1);
    if (obstructed) { blocked_rays++; return 1; }
    rays++;
    if (hit) memcpy(hit,end,12);
    else { reverse++; assert(!memcmp(start,end,12)); }
    return 0x8000;
}

static void spawn(unsigned player,unsigned expected,unsigned angle,unsigned heading) {
    memset(fc_game_pointer(STATE),0,PC_PLAYER_BYTES);
    fc_set_u8(STATE+PC_PLAYER_INDEX,player);
    fc_set_u8(STATE+785,77); /* Map writes must leave a pending override alone. */
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,STATE);
    fc_set_u16(SPAWN+0x24,256);
    fc_set_u32(SPAWN+12,42);
    fc_set_u32(PC_VIEW_HEAD,0);
    fc_set_u32(PC_VIEW_SERIAL,camera_id);
    fc_player_spawn(SPAWN,ACTOR);
    /* Pin the independent record offsets used by the weapon, map and
       score board consumers. A latch mask is followed by a full word. */
    assert(fc_get_u32(STATE+52)==FC_INPUT_CHANGE_TARGET && fc_get_u32(STATE+56)==2);
    assert(fc_get_u32(STATE+60)==FC_PLAYER_USE && fc_get_u32(STATE+64)==2);
    assert(fc_get_u32(STATE+68)==FC_INPUT_CAMERA && fc_get_u32(STATE+72)==2);
    assert(fc_get_u32(STATE+76)==FC_PLAYER_SPECIAL && fc_get_u32(STATE+80)==2);
    assert(fc_get_u32(STATE+796)==FC_INPUT_MAP && fc_get_u32(STATE+800)==2);
    assert(fc_get_u8(STATE+165)==3 && fc_get_u8(STATE+172)==(uint8_t)camera_id);
    assert(!fc_get_u8(STATE+784) && fc_get_u8(STATE+785)==77 && fc_get_u8(STATE+786)==255);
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
    /* A mode change resets the search and hold. It leaves the adjacent
       weapon latch, form and rise time intact. The kick applies either way. */
    unsigned char record[PC_PLAYER_BYTES];
    memcpy(record,fc_game_pointer(STATE),sizeof record);
    record[209]=1;
    if (applied) {
        record[164]=request;
        record[166]=record[167]=1;
        record[170]=record[171]=0;
        record[174]=900&255;
        record[175]=900>>8;
    }
    fc_player_requests(ACTOR);
    assert(!memcmp(record,fc_game_pointer(STATE),sizeof record));
    assert(fc_get_u16(ACTOR+12)==123 && !fc_get_u8(ACTOR+14));
    assert(fc_get_u16(STATE+0xd0)==256 && fc_get_u8(STATE+0xa4)==expected);
    assert(fc_get_u8(STATE+0xa6)==(applied?1:2) && fc_get_u8(STATE+0xa7)==(applied?1:2));
    assert(fc_get_u16(STATE+0xaa)==(applied?0:99) && fc_get_u16(STATE+0xae)==(applied?900:77));
}

/* An Assault respawn uses the original signed heading. It clears the
   life effects without refreshing the profile, key edges or camera. */
static void life_state(void) {
    unsigned char record[PC_PLAYER_BYTES];
    memset(record,0x55,sizeof record);
    memcpy(fc_game_pointer(STATE),record,sizeof record);
    fc_apply_spawn_pose(ACTOR,STATE,INT16_MIN);
    assert(fc_get_u16(ACTOR+176)==0x8000);
    record[173]=record[765]=1;
    assert(!memcmp(record,fc_game_pointer(STATE),sizeof record));
    fc_test_clear_transients(STATE);
    record[222]=record[327]=record[326]=0;
    record[804]=record[805]=record[806]=record[807]=0;
    record[208]=record[209]=record[162]=record[163]=0;
    assert(!memcmp(record,fc_game_pointer(STATE),sizeof record));
    fc_apply_spawn_pose(ACTOR,STATE,23);
    record[173]=record[765]=0;
    assert(fc_get_u16(ACTOR+176)==23 && !memcmp(record,fc_game_pointer(STATE),sizeof record));
}

static void temporary_views(void) {
    players[0]=fc_camera_defaults();
    camera_id=UINT32_MAX; /* Negative byte IDs must sign-extend on selection. */
    spawn(0,0,330,256);
    assert(update(0)==0 && !fc_get_u8(STATE+785));
    fc_set_u8(STATE+192,1); /* form change */
    unsigned draws=random_draws;
    obstructed=1;
    update(0);
    assert(blocked_rays==9 && fc_get_u8(STATE+785)==255 && random_draws==draws+1);
    /* Eight failed trials plus the normal view probe. Even after the
       path clears the search must stay latched until the form settles. */
    obstructed=0;
    update(0);
    assert(fc_get_u8(STATE+785)==255 && random_draws==draws+1);
    fc_set_u8(STATE+192,0);
    update(0);
    assert(!fc_get_u8(STATE+785));
    fc_set_u8(STATE+192,255);
    update(0);
    assert(fc_get_u8(STATE+785)==9+(random_draws&7) && random_draws==draws+2);

    /* A supply pad takes precedence even during Assault. A mission
       camera can still take the picture without clearing the pad. */
    fc_set_u32(SESSION+PC_SESSION_MODE,FC_SESSION_ASSAULT);
    update(0);
    assert(!fc_get_u8(STATE+785));
    fc_set_u16(STATE+160,256);
    update(0);
    assert(fc_get_u8(STATE+785)==17 && fc_get_u32(CAMERA+28)==512);
    fc_set_u32(PC_ACTIVATION_CENTER,GUIDE);
    fc_test_set_player(0,ACTOR);
    fc_set_u8(GUIDE+PC_CENTER_PRESET,1);
    fc_set_u16(GUIDE+238,(uint16_t)-204);
    fc_frame_players();
    assert(fc_get_u32(PC_VIEW)==CAMERA && fc_get_u32(CAMERA+32)==0u-204);
    update(0);
    assert(fc_get_u8(STATE+785)==17 && fc_get_u32(CAMERA+28)==330);
    fc_set_u32(PC_ACTIVATION_CENTER,0);
    update(0);
    assert(fc_get_u32(CAMERA+28)==512 && random_draws==draws+2);
    fc_set_u16(STATE+160,0);
    update(0);
    assert(!fc_get_u8(STATE+785));
}

/* Mode profiles extend past the seven ordinary choices. Verify their
   individual records independently of the startup code that writes them. */
static void profiles(void) {
    static const uint8_t flags[]={4,5,6,7,4,8,10,5,7,5,7,5,7,5,5};
    static const uint8_t first[]={0,0,0,0,5,18,18,6,6,7,7,0,0,8,1};
    for (unsigned i=0;i<sizeof flags;i++) {
        uint32_t record=pc_camera_mode(i);
        assert(record==0x48c468+8*i);
        assert(fc_get_u32(record+4)==flags[i]);
        assert(fc_get_u8(fc_get_u32(record)+1)==first[i]);
    }

    /* Only the first nine heights are prepared. The extra high view
       retains its sentinel, even when reset is called a second time. */
    static const uint32_t height[]={55296,128114,186368,55296,55296,95344,55296,55296,55296};
    uint8_t saved[19*20];
    memcpy(saved,fc_game_pointer(0x48c2a8),sizeof saved);
    fc_prepare_camera_heights();
    for (unsigned i=0;i<19;i++) {
        uint32_t record=pc_camera_preset(i);
        assert(record==0x48c2a8+20*i);
        if (i<9) {
            assert(fc_get_u32(record+4)==height[i]);
            assert(!memcmp(fc_game_pointer(record),saved+i*20,4));
            assert(!memcmp(fc_game_pointer(record+8),saved+i*20+8,12));
        } else {
            assert(!memcmp(fc_game_pointer(record),saved+i*20,20));
        }
    }
    assert(fc_get_u32(pc_camera_preset(18)+4)==UINT32_MAX);
    fc_set_u32(pc_camera_preset(1)+4,1234);
    fc_prepare_camera_heights();
    assert(fc_get_u32(pc_camera_preset(1)+4)==1234);
}

int main(void) {
    unsigned char *world=fc_game_storage_begin();
    fc_test_camera(fc_random_primary,NULL,NULL,NULL);
    fc_test_terrain(fc_floor_height,NULL,fc_cast_ray,NULL);
    assert(world);
    fc_geo_math(world);
    fc_geo_views(world);
    profiles();
    fc_geo_views(world);
    fc_set_u32(PC_SESSION,SESSION);
    fc_set_u32(PC_PHASE,FC_PHASE_PLAY);
    fc_set_u8(REGION+PC_REGION_FLAGS,FC_REGION_CAMERA);
    for (unsigned side=0;side<2;side++) for (unsigned i=0;i<3;i++)
        fc_set_u32(SESSION+pc_session_weapon_offset(side,i),0x100+side*3+i+5);

    players[0]=players[1]=fc_camera_defaults();
    spawn(0,0,330,256);
    /* A tap rearms on the first release. After a hold, one sample up
       followed by another press must leave the camera where it was. */
    assert(update(1)==1 && update(0)==1 && update(1)==2);
    assert(update(1)==2 && update(0)==2 && update(1)==2);
    assert(update(0)==2 && update(0)==2 && update(1)==3);
    assert(press()==4);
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
    temporary_views();
    life_state();
    fc_game_storage_end();
    return 0;
}
