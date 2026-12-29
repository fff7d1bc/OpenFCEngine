/* The host can return a voice from inside playback. Keep the resident
   line and portrait available until both components have finished. */
#include "record_setup.h"
#include "resources/game_stream.h"
void fc_stream_release_speech(void);
void fc_stream_watch(void);
#include "gameplay/rewrite_session_layout.h"
#include <assert.h>
#include <stdio.h>

enum { POOL=TEST_RECORD(0), ARCHIVE=0x491000, TABLE=0x492000,
       VOICE=0x493000, IMAGE=0x494000, PLAYER=0x495000,
       READY=4, FINISHED=8, PLAYING=48, LOADING=64 };

void fc_test_prepare_media(uint32_t pool,uint32_t archive,uint32_t table,uint32_t speech,uint32_t image);
uint32_t fc_test_queue_speech(uint32_t key,uint32_t actor,int priority);
void fc_test_service_speech(void);
void fc_test_supply_media(uint32_t kind);
uint32_t real_stream_radio_frame(void);
uint32_t real_stream_speech_key(void);
uint32_t real_stream_palette(void);

static unsigned bindings,loads,starts,stops;
static uint32_t now;
int fc_movie_volume(void) { return 7; }
int fc_music_volume(void) { return 0; }
uint32_t fc_music_queued(void) { assert(0); return 0; }
uint32_t fc_audio_now(void) { return now; }
void fc_bind_speech(uint32_t key,uint32_t actor) {
    if(actor)assert(key==3 && actor==PLAYER);
    else assert(key==UINT32_MAX);
    ++bindings;
}
void fc_speech_stop(void) { ++stops;fc_stream_release_speech(); }
int fc_speech_load(uint32_t key,uint32_t bytes,const void *data) {
    assert(key==2 && bytes==32 && data==fc_game_pointer(VOICE+52));
    assert((fc_stream_flags()&PLAYING)==PLAYING);
    ++loads;
    return 1;
}
int fc_speech_start(void) {
    ++starts;
    assert(starts==loads);
    fc_set_u32(PC_MISSION_CLOCK,now);
    return 1;
}
int main(void){
    assert(fc_test_world_begin());
    fc_set_u32(PC_PHASE,4);
    fc_set_u32(TABLE+28,200);
    fc_set_u32(VOICE,VOICE+48);
    fc_set_u32(VOICE+48,32);
    fc_set_u32(IMAGE,IMAGE+48);
    fc_set_u32(IMAGE+48,2);
    fc_test_prepare_media(POOL,ARCHIVE,TABLE,VOICE,IMAGE);

    assert(!fc_test_queue_speech(2,0,0));
    fc_test_service_speech();
    assert(bindings==1 && fc_stream_flags()==LOADING && real_stream_speech_key()==2);
    assert(!fc_test_queue_speech(2,PLAYER,0));
    fc_test_supply_media(6);
    fc_test_supply_media(5);
    assert(fc_stream_flags()==(READY|3));
    assert(real_stream_palette()==IMAGE+52);
    now=1000;
    assert(real_stream_radio_frame()==IMAGE+48+516);
    assert(fc_stream_frame_start()==970 && starts==1);
    assert(fc_test_queue_speech(2,0,0)==1);
    fc_stream_release_speech();
    fc_test_service_speech();
    assert(bindings==1);
    fc_set_u32(PC_MISSION_CLOCK,1030);
    assert(real_stream_radio_frame()==IMAGE+48+516+3072);
    fc_set_u32(PC_MISSION_CLOCK,1060);
    assert(!real_stream_radio_frame() && fc_stream_flags()==(READY|FINISHED|3));
    fc_test_service_speech();
    assert(bindings==2 && fc_stream_flags()==(READY|3));
    now=1200;
    assert(real_stream_radio_frame()==IMAGE+48+516);
    assert(fc_stream_frame_start()==1170 && starts==2 && !stops);
    assert(fc_test_queue_speech(3,PLAYER,1));
    fc_stream_release_speech();
    fc_set_u32(PC_MISSION_CLOCK,1260);
    assert(!real_stream_radio_frame());
    fc_test_service_speech();
    assert(bindings==3 && real_stream_speech_key()==3 && fc_stream_flags()==LOADING);
    now+=3000;
    fc_stream_watch();
    assert(!stops);
    now++;
    fc_stream_watch();
    assert(stops==1 && real_stream_speech_key()==UINT32_MAX && !fc_stream_flags());

    fc_game_storage_end();
    puts("PASS resident speech, device reentry, portrait timing and watchdog");
    return 0;
}
