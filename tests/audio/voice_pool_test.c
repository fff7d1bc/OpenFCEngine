/* Run a synthetic Cshd/Cwav pair through the live scene and real allocator.
   The device logs independent buffer identifiers and never opens hardware. */
#include "player_slots.h"
#include "audio/game_audio.h"
typedef uint32_t FcAudioBuffer;
#include "mission_pool.h"
#include "record_setup.h"
#include "gameplay/rewrite_session_layout.h"
#include <assert.h>

void fc_game_audio_begin(void);
void fc_game_audio_end(void);

void real_audio_resource(uint32_t item);
void real_enable_sound(int enabled);
void real_set_listener(unsigned slot,const int32_t point[3],uint32_t heading);
void real_audio_tick(unsigned listeners);
void real_repeat_sound(uint32_t actor,uint32_t event);
int real_add_actor_sound(uint32_t event,uint32_t owner,uint32_t x,uint32_t z);
void real_stop_actor_sound(int index);
int real_actor_sound_priority(int index);
void real_sound_event(uint32_t event,uint32_t actor);

static unsigned created,released,plays;
static uint8_t live[16],playing[16],gain_at[16],pan_at[16];
static unsigned size_at[16],first_byte[16];

int fc_mixer_open(void) {return 1;}
void fc_session_effects(int value) {assert(value==127 || value==101);}
void fc_session_speech_buffer(uint32_t id) {(void)id;assert(0);}
FcAudioBuffer fc_pcm_create(uint32_t bytes,unsigned channels,unsigned bits,unsigned rate) {
    if(!created)assert(bytes==220608 && channels==2 && bits==8 && rate==14260);
    else assert(channels==1 && bits==16 && rate==22050);
    FcAudioBuffer id=++created;
    assert(id<sizeof live);
    live[id]=1;
    size_at[id]=bytes;
    return id;
}
int fc_pcm_upload(FcAudioBuffer id,uint32_t offset,const void *data,uint32_t bytes) {
    assert(live[id] && !offset && size_at[id]==bytes);
    first_byte[id]=*(const uint8_t *)data;
    return 1;
}
FcAudioBuffer fc_pcm_duplicate(FcAudioBuffer id) {
    assert(live[id] && playing[id]);
    return fc_pcm_create(size_at[id],1,16,22050);
}
void fc_pcm_release(FcAudioBuffer id) {
    assert(live[id] && !playing[id]);
    live[id]=0;
    ++released;
}
int fc_pcm_rewind(FcAudioBuffer id) {assert(live[id]);return 1;}
int fc_pcm_play(FcAudioBuffer id,int loop) {
    assert(live[id] && !playing[id] && (size_at[id]==2 || loop));
    playing[id]=1;
    ++plays;
    return 1;
}
void fc_pcm_stop(FcAudioBuffer id) {assert(live[id]);playing[id]=0;}
int fc_pcm_levels(FcAudioBuffer id,uint32_t gain,uint32_t pan) {
    assert(playing[id]);
    gain_at[id]=gain;
    pan_at[id]=pan;
    return 1;
}
int fc_pcm_cursor(FcAudioBuffer id,uint32_t *position) {
    (void)id;(void)position;
    assert(0);
    return 0;
}

enum { CATALOGUE=TEST_RECORD(32), WAVE=TEST_RECORD(128),
       ACTOR=TEST_RECORD(256), PLAYER=TEST_RECORD(1024) };

static void load(uint32_t type,uint32_t data,uint32_t size) {
    uint32_t item=fc_pool_alloc(40,2);
    assert(item);
    fc_set_u32(item,data);
    fc_set_u32(item+24,type);
    fc_set_u32(item+28,33);
    fc_set_u32(item+32,size);
    real_audio_resource(item);
}

static void catalogue(void) {
    uint8_t *wave=fc_game_pointer(WAVE);
    memcpy(wave,"RIFF",4);
    wave[4]=104;
    memcpy(wave+8,"WAVEfmt ",8);
    wave[16]=16;
    wave[34]=16;
    memcpy(wave+36,"data",4);
    wave[40]=8;
    for(unsigned i=0;i<8;i++)wave[44+i]=i+1;
    memcpy(wave+52,"smpl",4);
    wave[56]=52;
    wave[104]=1;
    wave[108]=2;
    uint8_t book[]={4,0,1,0,0,0,1,0,10,0,9,0,33,0,15,2,1,1,17,69,70,129};
    memcpy(fc_game_pointer(CATALOGUE),book,sizeof book);
    load(0x43736864,CATALOGUE,sizeof book);
    load(0x43776176,WAVE,112);
    assert(!fc_get_u8(CATALOGUE+10) && fc_get_u8(CATALOGUE+14)==10);
    assert(created==3 && first_byte[2]==3 && size_at[2]==4);
    assert(first_byte[3]==1 && size_at[3]==2);
}

int main(void) {
    assert(fc_test_world_begin() && fc_arena_begin());
    fc_test_set_player(0,ACTOR);
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,PLAYER);
    fc_game_audio_begin();
    fc_set_effects_volume(101);
    catalogue();
    real_enable_sound(1);
    real_set_listener(0,(int32_t[]){0,0,0},0);
    real_audio_tick(1);
    real_sound_event(69,0);
    assert(!plays);
    real_repeat_sound(ACTOR,69);
    real_repeat_sound(ACTOR,69);
    assert(plays==2 && playing[2] && playing[3] && gain_at[2]==101 && pan_at[2]==64);
    real_sound_event(70,0);
    assert(plays==3 && playing[4]);
    int row=real_add_actor_sound(129,3,200,30);
    assert(row==0 && !real_actor_sound_priority(row));
    fc_set_u32(PC_MISSION_REAL_CLOCK,300);
    real_audio_tick(1);
    /* A deferred repeat survives the long frame. The actor is ranked
       but cannot displace an equal priority voice at the sample cap. */
    assert(plays==3 && real_actor_sound_priority(row) && playing[2]);
    fc_set_u32(PC_MISSION_REAL_CLOCK,330);
    real_audio_tick(1);
    assert(plays==5 && playing[2] && playing[4]);
    real_stop_actor_sound(row);
    assert(!playing[2] && !real_actor_sound_priority(row));
    fc_game_audio_end();
    assert(created==released);
    fc_arena_end();
    fc_game_storage_end();
    return 0;
}
