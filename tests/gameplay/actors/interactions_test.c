/* Keep these independent byte offsets. A producer and its consumer
   moving a field together must still break this test. */
#include "player_slots.h"
#include "gameplay/mission_view.h"
#include "gameplay/actors/actor_callbacks.h"
#include "terrain_queries.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/physics/floor.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "math/native_geometry.h"
#include "platform/records.h"
#include "wreckage_queries.h"
#include "rendering/models/animation.h"
#include <assert.h>

void fc_flash_range(const volatile uint32_t point[3]);
#include <stdlib.h>

static uint32_t memory[0x520000/4];
FcRecordPage fc_record_pages[FC_RECORD_PAGES];

enum {
    TRIGGER=0x10000, FIRST=0x13000, SECOND=0x14000, HEAD=0x50e400,
    TELEPORTER=0x20000, REQUEST=0x21000, DEF=0x22000,
    PROXY=0x23020, SUBJECT=0x24040, PLAYER=0x25000, MODEL=0x26000, BOXES=0x27000,
    FLASH=0x511f6c, DELTA=0x511f58, COUNT=0x511f50,
    PARTNER=0x28000, STATE=0x29000, PICKUP=0x2a000, PAD=0x2b000, SESSION=0x2c000,
    MARKER=0x2d000
};
static unsigned heights,scripts,sockets;
static unsigned special_layers,filter,value,subject_class,slot;

static uint32_t teleport(unsigned code,unsigned other) {
    FcActorMessage message=fc_actor_message(code,TELEPORTER,other,0x12345678);
    return fc_teleport_method(message);
}

/* Supply the definition only after the common initializer has run.
   The two height services also change the offsets that setup must read. */
uint32_t fc_common_actor_method(FcActorMessage message) {
    if (message.actor==TRIGGER || message.actor==MARKER) {
        assert(message.method==2 && message.argument==REQUEST);
        return 0;
    }
    assert(message.method==2 && message.actor==TELEPORTER && message.argument==REQUEST && message.extra==0x12345678);
    fc_set_u32(REQUEST+8,DEF);
    fc_set_u32(TELEPORTER+80,51);
    fc_set_u32(TELEPORTER+88,71);
    return 0;
}
static uint32_t ranked(const volatile uint32_t point[3],int32_t rank) {
    if (!point[0] && !point[2]) {
        assert(rank==-1);
        return 0;
    }
    if (heights++==0) {
        assert(fc_get_u32(TELEPORTER+160)==point[0]);
        assert(rank==(special_layers?-1:-130));
        assert(point[0]==62 && point[1]==0 && point[2]==(uint32_t)-82);
        fc_set_u16(DEF+44,(uint16_t)-3);
        fc_set_u8(DEF+47,special_layers?1:0xfe);
        return 728;
    }
    assert(heights==2 && point[0]==fc_get_u32(TELEPORTER+80));
    assert(rank==(special_layers?-2:252));
    assert(point[0]==51 && point[2]==71 && fc_get_u32(TELEPORTER+164)==680);
    fc_set_u16(DEF+54,5);
    return 920;
}

static void construct(unsigned kind,unsigned target,int sentinels) {
    heights=0;
    special_layers=sentinels;
    fc_set_u32(REQUEST+8,0);
    fc_set_u32(DEF+36,(uint32_t)-41);
    fc_set_u32(DEF+40,31);
    fc_set_u16(DEF+44,19);
    fc_set_u8(DEF+46,sentinels?0:0x80);
    fc_set_u8(DEF+47,4);
    fc_set_u8(DEF+48,0x95);
    fc_set_u8(DEF+49,kind);
    fc_set_u16(DEF+50,target);
    fc_set_u16(DEF+52,(uint16_t)-7);
    fc_set_u16(DEF+54,29);
    fc_set_u32(TELEPORTER+36,sentinels?0:0x80000);
    fc_set_u8(TELEPORTER+114,0xff);
    fc_set_u32(TELEPORTER+164,999);
    assert(teleport(2,REQUEST)==0 && heights==2);
    assert(fc_get_u32(TELEPORTER+84)==1000 && fc_get_u32(TELEPORTER+96)==1000);
    assert(fc_get_u32(TELEPORTER+104)==(uint32_t)-112);
    assert(fc_get_u16(TELEPORTER+108)==(uint16_t)-7 && fc_get_u16(TELEPORTER+110)==(uint16_t)-7);
    assert(fc_get_u8(TELEPORTER+114)==(sentinels?0xff:0xef));
    assert(fc_get_u32(TELEPORTER+36)==(sentinels?0xa00011:0xa80011));
    filter=kind==1 && target==1?8:kind;
    value=target;
    assert(fc_get_u8(TELEPORTER+172)==0x95 && fc_get_u8(TELEPORTER+173)==filter);
    assert(fc_get_u16(TELEPORTER+174)==value);
}

uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner) {
    if (owner==TRIGGER) {
        assert(program==DEF && !event && initial==UINT32_MAX);
        assert(fc_get_u8(TRIGGER+14)==122 && fc_get_u8(TRIGGER+15)==1);
        fc_set_u16(TRIGGER+16,120+99*256);
        return 0;
    }
    if (owner==PAD) {
        assert(program==DEF && !event && initial==0x4123);
        assert(fc_get_u16(SUBJECT+28)==100);
        fc_set_u16(PAD+204,5);
        return 0;
    }
    assert(fc_get_u32(SUBJECT+80)==62 && fc_get_u32(SUBJECT+84)==680 && fc_get_u32(SUBJECT+88)==(uint32_t)-82);
    assert(fc_get_u32(SUBJECT+92)==62 && fc_get_u32(SUBJECT+96)==728 && fc_get_u32(SUBJECT+100)==(uint32_t)-82);
    assert(fc_get_u32(PROXY+80)==42);
    assert(program==0x1234 && event==0 && initial==0x4123 && owner==TELEPORTER);
    assert(fc_get_u16(FLASH)==(subject_class==1 && slot==0?300:11));
    assert(fc_get_u16(FLASH+2)==(subject_class==1 && slot==1?300:22));
    assert(fc_get_u16(FLASH-2)==(subject_class==1 && slot==255?300:33));
    ++scripts;
    return 0;
}
static void contact(unsigned actor,unsigned after,unsigned index) {
    subject_class=after;
    slot=index;
    fc_set_u32(FLASH,0x0016000b);
    fc_set_u16(FLASH-2,33);
    fc_set_u8(SUBJECT+22,after);
    fc_set_u32(SUBJECT+172,PLAYER);
    fc_set_u8(PLAYER+193,slot);
    fc_set_u16(SUBJECT+20,0xc123);
    fc_set_u32(SUBJECT+60,65536);
    fc_set_u16(BOXES-8+2,3); /* local Y for frame -1 */
    fc_set_u32(SUBJECT+40,MODEL);
    fc_set_u32(MODEL+52,BOXES);
    fc_set_u16(SUBJECT+112,0xffff);
    fc_set_u32(SUBJECT+80,0);
    fc_set_u32(TELEPORTER+148,0x1234);
    unsigned before=scripts;
    assert(teleport(11,actor)==0 && scripts==before+1);
}
void fc_sound_point(uint32_t event,uint32_t x,uint32_t z) {
    (void)event; (void)x; (void)z; abort();
}

static void views(void) {
    enum { EXIT_AGE=0x499730, CURSOR=0x511dc0, PACKET=0x37000 };
    fc_set_u32(CURSOR,PACKET);
    fc_set_u32(DELTA,31);
    fc_set_u16(EXIT_AGE+2,10);
    fc_view_fade(1,0);
    assert(fc_get_u16(EXIT_AGE+2)==41 && fc_get_u16(FLASH+2)==300);
    assert(fc_get_u16(FLASH)==11 && fc_get_u32(CURSOR)==PACKET);
    fc_set_u16(EXIT_AGE+2,0);
    fc_view_fade(1,0);
    assert(fc_get_u16(FLASH+2)==254 && fc_get_u16(FLASH)==11);
    assert(fc_get_u32(CURSOR)==PACKET+56 && fc_get_u32(PACKET+24)==0x7f7f7f00);
    assert(fc_get_u16(PACKET+44)==1280 && fc_get_u16(PACKET+50)==1920);
    fc_set_u32(COUNT,1);
    fc_test_set_player(0,SUBJECT);
    fc_test_set_player(1,PROXY);
    /* The teleporter checks resume at their old coordinates afterward. */
    uint32_t positions[6];
    for (unsigned i=0;i<3;i++) {
        positions[i]=fc_get_u32(SUBJECT+80+4*i);
        positions[i+3]=fc_get_u32(PROXY+80+4*i);
        uint32_t point=fc_get_u32(TELEPORTER+80+4*i);
        fc_set_u32(SUBJECT+80+4*i,point+(i==0?0x5000:0));
        fc_set_u32(PROXY+80+4*i,point+(i==2?0x6200:0));
    }
    fc_flash_range(fc_game_pointer(TELEPORTER+80));
    assert(fc_get_u16(FLASH)==360 && fc_get_u16(FLASH+2)==254);
    fc_set_u32(COUNT,2);
    fc_flash_range(fc_game_pointer(TELEPORTER+80));
    assert(fc_get_u16(FLASH)==360 && fc_get_u16(FLASH+2)==358);
    for (unsigned i=0;i<3;i++) {
        fc_set_u32(SUBJECT+80+4*i,positions[i]);
        fc_set_u32(PROXY+80+4*i,positions[i+3]);
    }
}

static void teleporters(void) {
    assert(teleport(1,0)==176);
    fc_set_u8(PROXY+22,18);
    fc_set_u32(PROXY+180,SUBJECT);
    fc_set_u32(PROXY+80,42);
    construct(1,18,1);
    assert(teleport(10,PROXY)==1);
    construct(2,1,1);
    assert(teleport(10,PROXY)==0);
    construct(1,1,0);
    fc_set_u8(SUBJECT+22,1);
    assert(teleport(10,SUBJECT)==1);
    fc_set_u8(SUBJECT+22,5);
    assert(teleport(10,SUBJECT)==0);
    assert(teleport(10,PROXY)==1);
    contact(PROXY,1,1);
    views();
    contact(SUBJECT,1,0);
    contact(SUBJECT,1,255);
    contact(PROXY,5,0);
}

static void trigger(unsigned code) {
    assert(!fc_contact_trigger_method(fc_actor_message(code,TRIGGER,REQUEST,0)));
}

void fc_trace_mounts(void (*replace)(uint32_t,uint32_t),void (*socket)(uint32_t,uint32_t));
static void observed_socket(uint32_t instance,uint32_t index) {
    assert(instance==SECOND+40 && index==2);
    ++sockets;
}

static void setup(unsigned cls, uint16_t number, uint8_t point) {
    memset(memory+TRIGGER/4,0,184);
    memset(memory+DEF/4,0,80);
    fc_set_u8(TRIGGER+22,cls);
    fc_set_u32(REQUEST+8,DEF);
    fc_set_u16(DEF+44,number);
    fc_set_u8(DEF+46,point);
    trigger(2);
}
static void roster(void) {
    assert(fc_find_actor_by_id(0)==0);
    assert(fc_find_actor_by_number(0)==0);
    fc_set_u32(HEAD,FIRST);
    fc_set_u32(FIRST,SECOND);
    /* With a nonempty roster these lookups have no special case for zero. */
    assert(fc_find_actor_by_id(0)==FIRST);
    assert(fc_find_actor_by_number(0)==FIRST);
    fc_set_u32(FIRST+8,7);
    fc_set_u16(FIRST+20,8);
    fc_set_u32(SECOND+8,0x40000007);
    fc_set_u16(SECOND+20,7);
    assert(fc_find_actor_by_id(7)==FIRST);
    assert(fc_find_actor_by_id(0x40000007)==SECOND);
    assert(fc_find_actor_by_number(7)==SECOND);
    assert(fc_find_actor_by_number(0x40000007)==0);
    assert(fc_find_actor_by_id(8)==0);
    fc_set_u16(FIRST+20,7);
    assert(fc_find_actor_by_number(7)==FIRST);
    fc_set_u16(FIRST+20,8);
}
static void follow(void) {
    setup(14,7,0);
    trigger(6);
    assert(!fc_get_u32(TRIGGER+168) && !fc_get_u32(TRIGGER+172));
    setup(38,7,0);
    assert(fc_get_u32(TRIGGER+168)==0 && fc_get_u32(TRIGGER+172)==7 && fc_get_u8(TRIGGER+177)==1);
    fc_set_u32(SECOND+44,0x5678);
    fc_set_u32(SECOND+80,29);
    fc_set_u32(SECOND+84,31);
    fc_set_u32(SECOND+88,37);
    trigger(6);
    assert(!sockets && fc_get_u8(TRIGGER+177)==0);
    assert(fc_get_u32(TRIGGER+168)==SECOND && fc_get_u32(TRIGGER+172)==0x40000007);
    assert(fc_get_u32(TRIGGER+44)==0x5678);
    assert(fc_get_u32(TRIGGER+92)==29 && fc_get_u32(TRIGGER+96)==31 && fc_get_u32(TRIGGER+100)==37);

    /* A different actor now matches number 7 first. The live binding wins. */
    fc_set_u16(FIRST+20,7);
    fc_set_u32(SECOND+80,41);
    trigger(6);
    assert(fc_get_u32(TRIGGER+92)==41);
    /* Reuse the same slot with the same low bits but a different identity. */
    fc_set_u32(SECOND+8,0x80000007);
    fc_set_u32(SECOND+80,43);
    trigger(6);
    assert(fc_get_u32(TRIGGER+172)==0xfffffffdu && fc_get_u32(TRIGGER+92)==41);
    assert(fc_get_u32(TRIGGER+168)==SECOND);
    fc_set_u16(FIRST+20,8);
    fc_set_u32(SECOND+80,17);
    fc_set_u32(SECOND+84,19);
    fc_set_u32(SECOND+88,23);
    fc_trace_mounts(NULL,observed_socket);
    setup(38,7,3);
    trigger(6);
    fc_trace_mounts(NULL,NULL);
    assert(sockets==1);
    assert(fc_get_u32(TRIGGER+92)==17 && fc_get_u32(TRIGGER+96)==19 && fc_get_u32(TRIGGER+100)==23);
}
static void miss(void) {
    fc_set_u16(SECOND+20,0xffff);
    assert(fc_find_actor_by_number(0xffff)==SECOND);
    setup(38,0xffff,0);
    assert(fc_get_u32(TRIGGER+172)==UINT32_MAX);
    trigger(6);
    assert(!fc_get_u32(TRIGGER+168) && fc_get_u32(TRIGGER+172)==0xfffffffdu);
    /* Even if a matching carrier appears later, lookup is not retried. */
    fc_set_u32(TRIGGER+172,8);
    trigger(6);
    assert(!fc_get_u8(TRIGGER+177) && !fc_get_u32(TRIGGER+168));
}

static unsigned meters,effects;

void fc_stop_actor_sound(int32_t voice) { (void)voice; abort(); }

void fc_update_meter(uint32_t player,unsigned index,uint32_t amount) {
    assert((player==PLAYER || player==STATE) && !index);
    assert(amount==fc_get_u16((player==PLAYER?SUBJECT:PARTNER)+28));
    ++meters;
}

uint32_t fc_request_effect(uint32_t actor,uint32_t code,const void *data,uint32_t bank,uint32_t handler) {
    assert(actor==SUBJECT && code==200 && bank==1 && !handler);
    const uint32_t *placement=data;
    assert(placement[17]==PROXY+40 && ((const uint8_t *)placement)[73]==64);
    ++effects;
    return 0;
}

uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector) {
    assert(actor==PAD && state==PAD+160 && elapsed==8 && !selector);
    return 4;
}

void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    assert(instance==PAD+40 && frame==0);
}

uint32_t fc_clip_select(uint32_t state,uint32_t index,uint32_t request,uint8_t flags) {
    assert(state==PAD+160 && request==1);
    assert(((index==1 || index==3) && flags==1) || (!index && !flags));
    return 0;
}

static void pickup(void) {
    fc_set_u32(0x511f80,SESSION);
    fc_set_u32(COUNT,2);
    fc_test_set_player(0,SUBJECT);
    fc_test_set_player(1,PARTNER);
    fc_set_u8(SUBJECT+22,1);
    fc_set_u32(SUBJECT+172,PLAYER);
    fc_set_u32(PARTNER+172,STATE);
    fc_set_u16(SUBJECT+28,40);
    fc_set_u16(PARTNER+28,98);
    fc_set_u16(SUBJECT+30,100);
    fc_set_u16(PARTNER+30,100);
    /* Exercise the actual weapon banks as well as the pickup mask. */
    const uint32_t weapon=0x4c9678;
    fc_set_u32(weapon+6*84,1);
    fc_set_u8(weapon,12);
    fc_set_u16(weapon+8,30);
    fc_set_u16(weapon+40,11);
    fc_set_u8(weapon+42,7);
    fc_set_u8(PLAYER+145,12);
    fc_set_u8(PLAYER+146,12);
    fc_set_u32(PICKUP+8,7);
    for (unsigned i=0;i<3;i++) {
        fc_set_u32(SUBJECT+80+4*i,16);
        fc_set_u32(PICKUP+180+4*i,17);
    }
    fc_set_u32(PICKUP+200,0xe0024);
    fc_set_u32(PICKUP+204,10);
    fc_set_u32(PICKUP+208,7);
    fc_set_u32(DELTA,24);
    FcActorMessage hit=fc_actor_message(11,PICKUP,PROXY,0);
    fc_set_u32(SUBJECT+88,17);
    assert(!fc_pickup_method(hit));
    assert(!meters && fc_get_u32(PICKUP+208)==7);
    fc_set_u32(SUBJECT+88,16);
    assert(!fc_pickup_method(hit));
    assert(meters==2 && fc_get_u32(PICKUP+8)==7);
    assert(fc_get_u16(PLAYER+136)==3 && fc_get_u16(PLAYER+140)==11);
    assert(fc_get_u8(PLAYER+148)==7);
    assert(!fc_get_u16(STATE+136) && !fc_get_u16(STATE+140));
    assert(fc_get_u16(SUBJECT+28)==46 && fc_get_u16(PARTNER+28)==100);
    assert(fc_get_u32(PICKUP+208)==1);
    assert(fc_get_u16(PLAYER+804)==13500 && fc_get_u16(PLAYER+806)==6000);
    assert(!fc_get_u16(STATE+804) && !fc_get_u16(STATE+806));
    fc_set_u32(DELTA,8);
    fc_set_u32(PICKUP+200,0x2020000);
    assert(!fc_pickup_method(hit));
    assert(meters==2 && !fc_get_u32(PICKUP+8) && fc_get_u32(PICKUP+208)==9);
}

static void pad(void) {
    fc_set_u32(SESSION+92,1);
    fc_set_u32(SUBJECT+220,PROXY);
    fc_set_u16(SUBJECT+20,0xc123);
    fc_set_u32(PAD+156,DEF);
    fc_set_u8(DEF,1);
    /* Pair permission is independent of using the pad. An idle pad
       opens on approach. A ready pad also checks the use latch. */
    FcActorMessage query=fc_actor_message(10,PAD,PROXY,0);
    fc_set_u8(PAD+188,8);
    fc_set_u16(PAD+186,1);
    fc_set_u16(PAD+198,-1024);
    assert(fc_supply_pad_method(query)==1 && !fc_get_u8(PAD+189));
    fc_set_u16(PAD+198,0);
    assert(fc_supply_pad_method(query)==1 && fc_get_u8(PAD+189)==1);
    fc_set_u8(PAD+189,2);
    fc_set_u32(PAD+104,1);
    fc_set_u32(PLAYER+64,1);
    assert(fc_supply_pad_method(query)==1 && fc_get_u8(PAD+189)==2);
    fc_set_u32(PLAYER+64,0);
    assert(fc_supply_pad_method(query)==1 && fc_get_u8(PAD+189)==5);
    assert(fc_get_u16(PAD+204)==400 && fc_get_u32(PAD+208)==SUBJECT && meters==2);
    fc_set_u32(PAD+180,0x1020000);
    fc_set_u16(PAD+196,0xffff);
    fc_wreckage_motion(73);
    assert(!fc_supply_pad_method(fc_actor_message(6,PAD,8,0)));
    assert(!fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,0,0,0));
    /* The script cut the live timer to five. Closing and rearming
       consume the same tick, and the proxy gets exactly one effect. */
    assert(meters==3 && effects==1 && !fc_get_u16(PLAYER+160));
    assert(fc_get_u16(PAD+204)==0xfffd && !fc_get_u8(PAD+189));
    assert(fc_get_u32(PAD+192)==(uint32_t)-8);
}

static void queue(void) {
    setup(14,0,0);
    fc_set_u16(TRIGGER+12,7);
    fc_set_u16(TRIGGER+14,122+256);
    fc_set_u16(TRIGGER+16,121+8*256);
    fc_set_u8(TRIGGER+160,48);
    fc_set_u32(TRIGGER+156,DEF);
    fc_set_u8(DEF,1);
    trigger(6);
    assert(fc_get_u16(TRIGGER+12)==7 && !fc_get_u8(TRIGGER+14));
    assert(fc_get_u16(TRIGGER+162)==99 && fc_get_u8(TRIGGER+160)==32);
    assert(fc_get_u8(TRIGGER+161)==0);
}

/* The pending attachment replaces one descriptor byte. The mode word,
   eight styles and eight position pairs retain the authored bytes. */
static void marker(void) {
    fc_set_u32(REQUEST+8,DEF);
    fc_set_u32(DEF+36,0x4433ee02);
    for (unsigned i=0;i<44;i++) fc_set_u8(DEF+40+i,0x80+i);
    memset(fc_game_pointer(MARKER+159),0x6d,50);
    assert(!fc_map_marker_method(fc_actor_message(2,MARKER,REQUEST,0)));
    assert(fc_get_u32(MARKER+160)==0x44330102);
    assert(!memcmp(fc_game_pointer(MARKER+164),fc_game_pointer(DEF+40),44));
    assert(fc_get_u8(MARKER+159)==0x6d && fc_get_u8(MARKER+208)==0x6d);
}

/* A screen waits for its first frame, then holds the HUD off until the
   signed stream ID changes. Further ticks must not release a second time. */
static void video_surface(void) {
    fc_set_u32(0x511c10,256);
    fc_set_u32(0x50e8ec,0);
    fc_set_u32(0x50e8f0,0xffff8001u);
    fc_set_u32(FIRST+36,0x28);
    fc_set_u8(FIRST+160,0x81);
    fc_set_u16(FIRST+164,0x8001);
    assert(!fc_video_surface_method(fc_actor_message(6,FIRST,0,0)));
    assert(fc_get_u8(FIRST+160)==0x81 && fc_get_u32(0x511c10)==256);
    fc_set_u32(0x50e8ec,MODEL);
    assert(!fc_video_surface_method(fc_actor_message(6,FIRST,0,0)));
    assert(!fc_video_surface_method(fc_actor_message(6,FIRST,0,0)));
    assert(fc_get_u8(FIRST+160)==0x83 && fc_get_u32(0x511c10)==256);
    fc_set_u32(0x50e8f0,0x8001);
    assert(!fc_video_surface_method(fc_actor_message(6,FIRST,0,0)));
    assert(!fc_video_surface_method(fc_actor_message(6,FIRST,0,0)));
    assert(fc_get_u32(0x511c10)==255 && fc_get_u8(FIRST+160)==0x80);
    assert(fc_get_u16(FIRST+164)==0xfff6 && fc_get_u32(FIRST+36)==0x20);
}

/* No rendering or player callbacks may run other than those checked above. */
void fc_refresh_injury(uint32_t a,int32_t h) { (void)a; (void)h; abort(); }
int fc_wide_model(uint32_t a,const void *b,uint32_t c) { (void)a; (void)b; (void)c; abort(); }
void fc_clip_initialize(uint32_t a,uint32_t b,int c,uint32_t d) {
    (void)a; (void)b; (void)c; (void)d; abort();
}
uint32_t fc_stream_palette(void) { abort(); }

int main(void) {
    for (unsigned i=0;i<sizeof memory/65536;i++)
        fc_record_pages[i]=(FcRecordPage){(uint8_t *)memory+65536*i,sizeof memory-65536*i};
    fc_test_terrain(NULL,ranked,NULL,NULL);
    roster();
    follow();
    miss();
    queue();
    teleporters();
    pickup();
    pad();
    marker();
    video_surface();
    return 0;
}
