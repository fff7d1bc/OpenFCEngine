/* A synthetic catalogue exercises the production queues and sample reader.
   Use independent buffer identifiers to count every borrow and release. */
#include "audio/voice_pool.h"
#include <assert.h>
#include <string.h>

static unsigned created,released;
static uint8_t live[16],playing[16],gain_at[16],pan_at[16];
static unsigned size_at[16],first_byte[16];

FcAudioBuffer fc_pcm_create(uint32_t bytes,unsigned channels,unsigned bits,unsigned rate) {
    assert(channels==1 && bits==16 && rate==22050);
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
    assert(live[id]);
    return fc_pcm_create(size_at[id],1,16,22050);
}
void fc_pcm_release(FcAudioBuffer id) {
    assert(live[id] && !playing[id]);
    live[id]=0;
    ++released;
}
int fc_pcm_rewind(FcAudioBuffer id) { assert(live[id]); return 1; }
int fc_pcm_play(FcAudioBuffer id,int loop) {
    assert(live[id] && !playing[id] && loop);
    playing[id]=1;
    return 1;
}
void fc_pcm_stop(FcAudioBuffer id) { assert(live[id]); playing[id]=0; }
int fc_pcm_levels(FcAudioBuffer id,uint32_t gain,uint32_t pan) {
    assert(live[id]);
    gain_at[id]=gain;
    pan_at[id]=pan;
    return 1;
}

static FcSample *catalogue(void) {
    uint8_t wave[112]={0};
    memcpy(wave,"RIFF",4);
    wave[4]=sizeof wave-8;
    memcpy(wave+8,"WAVEfmt ",8);
    wave[16]=16;
    wave[34]=16;
    memcpy(wave+36,"data",4);
    wave[40]=8;
    for (unsigned i=0;i<8;i++) wave[44+i]=i+1;
    memcpy(wave+52,"smpl",4);
    wave[56]=52;
    wave[104]=1;
    wave[108]=2;
    uint8_t h[12]={9,0,33,0,15,2,1,1,17,69,70,129};
    assert(fc_load_sample(h,wave,sizeof wave));
    assert(!h[0] && h[4]==10);
    FcSample *sample=fc_sample_lookup(17,1);
    assert(sample==&fc_audio_pool.samples[0] && sample->count==1 && sample->limit==2);
    assert(sample->variant[0].key==33 && sample->prefix==1);
    assert(first_byte[1]==3 && size_at[1]==4);
    assert(first_byte[2]==1 && size_at[2]==2);
    assert(!fc_sample_lookup(17,0));
    assert(!fc_sample_lookup(69,0) && fc_sample_lookup(69,1)==sample);
    assert(fc_sample_lookup(70,0)==sample && fc_sample_lookup(129,1)==sample);
    assert(!fc_sample_lookup(0,0) && !fc_sample_lookup(130,1));
    h[0]=12;
    h[8]=h[9]=h[10]=h[11]=0;
    assert(!fc_load_sample(h,wave,sizeof wave-1));
    wave[56]=255;
    assert(!fc_load_sample(h,wave,sizeof wave));
    assert(created==2);
    return sample;
}

static void reuse(FcSample *sample) {
    FcVoice *a=fc_take_voice(50,1,FC_VOICE_SPATIAL,sample);
    FcVoice *b=fc_take_voice(50,1,FC_VOICE_SPATIAL,sample);
    assert(a && b && sample->first==a && a->by_sample.next==b);
    assert(!fc_take_voice(127,10,FC_VOICE_TRANSIENT,sample));
    assert(fc_play_variant(sample,a,32,101));
    assert(fc_play_variant(sample,b,76,80));
    assert(a->buffer==1 && b->buffer==3 && sample->variant[0].borrowed);
    fc_duck_voices();
    assert(gain_at[1]==50 && pan_at[1]==32 && gain_at[3]==40 && pan_at[3]==76);
    fc_restore_voices();
    assert(gain_at[1]==101 && gain_at[3]==80);
    FcVoice *owner=a;
    a->owner=&owner;
    FcVoiceHandle held=fc_hold_voice(a);
    assert(fc_held_voice(held)==a);
    assert(!fc_take_voice(50,1,FC_VOICE_TRANSIENT,sample));
    FcVoice *replacement=fc_take_voice(51,1,FC_VOICE_TRANSIENT,sample);
    assert(replacement==a && !owner && !fc_held_voice(held));
    assert(!sample->variant[0].borrowed && live[1] && !playing[1]);
    assert(sample->active==2 && sample->first==b);
    fc_voice_rescore(replacement,1);
    assert(sample->first==replacement && b->by_sample.prev==replacement);
    fc_stop_voice(b);
    assert(!live[3] && released==1);
    fc_stop_voice(replacement);
    assert(!sample->active && !sample->first);
}

static void exhaustion(void) {
    FcVoiceHandle held[FC_VOICE_CAPACITY];
    fc_audio_pool.next_serial=UINT32_MAX;
    for (unsigned i=0;i<FC_VOICE_CAPACITY;i++) {
        held[i]=fc_hold_voice(fc_reserve_voice());
        assert(held[i].serial==(i?i:UINT32_MAX));
    }
    assert(!fc_reserve_voice());
    for (unsigned i=0;i<FC_VOICE_CAPACITY;i++) {
        fc_release_voice(&held[i]);
        assert(!held[i].voice);
    }
}

int main(void) {
    fc_voice_pool_begin();
    reuse(catalogue());
    exhaustion();
    fc_samples_clear();
    fc_samples_reset();
    assert(!fc_sample_lookup(17,1) && created==released && released==3);
    return 0;
}
