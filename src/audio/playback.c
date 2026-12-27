/* Radio speech and streamed music share the game voice pool. Only the
   mixer advances an individual playback cursor. */
#include "playback.h"
#include "game_audio.h"
#include "audio_world.h"
#include "native_speech.h"
#include "native_music.h"
#include "resources/game_stream.h"
#ifdef FC_DESKTOP_PLAYER
#include "core/play_session.h"
#endif
#include <stddef.h>

static struct {
    uint32_t key,actor,generation;
    uint32_t speaker,end,duration;
    FcVoiceHandle handle;
    int positional,active;
} speech;

static struct {
    FcVoice *voice;
    uint32_t packet,available,write,previous,ticks;
    int playing,volume;
} music;

void fc_bind_speech(uint32_t key,uint32_t actor) {
    speech.key=key;
    if (key!=UINT32_MAX) {
        speech.actor=actor;
        speech.generation=fc_audio_generation(actor);
    }
}

int fc_speech_matches(uint32_t key) {
    return key!=UINT32_MAX && key==speech.key;
}

int fc_speech_active(void) {
    return speech.active;
}

FcVoice *fc_speech_voice(void) {
    return fc_held_voice(speech.handle);
}

void fc_speech_stop(void) {
    if (speech.active) {
        speech.active=0;
        if (!speech.positional) fc_restore_voices();
    }
    fc_release_voice(&speech.handle);
    speech.end=0;
    fc_stream_release_speech();
}

static int place_speaker(FcVoice *voice) {
    /* Actor slots may have already been reused when a line is ready. */
    if (!fc_speech_matches(speech.speaker) || !speech.actor ||
        fc_audio_generation(speech.actor)!=speech.generation) return 0;
    uint8_t gain,pan;
    fc_speech_levels(speech.actor,&gain,&pan);
    fc_pcm_levels(voice->buffer,(int8_t)gain,(int8_t)pan);
    return 1;
}

void fc_speech_tick(void) {
    if (speech.end ? fc_speech_time(speech.end,fc_audio_now())!=FC_SPEECH_CURRENT
                   : speech.active)
        fc_speech_stop();
    if (!fc_audio_running() || !speech.active || !speech.positional) return;
    FcVoice *voice=fc_speech_voice();
    if (!voice || !place_speaker(voice)) fc_speech_stop();
}

int fc_speech_load(uint32_t key,uint32_t bytes,const void *data) {
    if (!fc_audio_running()) return 0;
    if (speech.active) fc_speech_stop();
    speech.end=0;
    FcVoice *voice=fc_take_voice(127,10,FC_VOICE_SPATIAL,NULL);
    if (!voice) return 0;
    speech.handle=fc_hold_voice(voice);
    speech.positional=fc_speech_matches(key);
    speech.speaker=speech.positional ? key : UINT32_MAX;
    voice->buffer=fc_pcm_create(bytes,1,8,22050);
    if (voice->buffer) {
#ifdef FC_DESKTOP_PLAYER
        fc_session_speech_buffer(voice->buffer);
#endif
        if (fc_pcm_upload(voice->buffer,0,data,bytes)) {
            int32_t ticks=(int32_t)(bytes*300u)/22050;
            speech.duration=ticks>3000 ? 2100 : (uint32_t)ticks;
            return 1;
        }
    }
    fc_release_voice(&speech.handle);
    return 0;
}

int fc_speech_start(void) {
    FcVoice *voice=fc_speech_voice();
    if (!voice) return speech.active;
    fc_pcm_rewind(voice->buffer);
    if (speech.positional) {
        if (!place_speaker(voice)) {
            fc_speech_stop();
            return 0;
        }
    } else {
        unsigned volume=fc_movie_volume();
        unsigned gain=fc_sound_volume(volume+(volume>>1));
        if (volume) fc_duck_voices();
        fc_pcm_levels(voice->buffer,gain,FC_CENTER_PAN);
    }
    if (!fc_pcm_play(voice->buffer,0)) {
        fc_speech_stop();
        return 0;
    }
    speech.active=1;
    speech.end=fc_audio_now()+speech.duration;
    return 1;
}

void fc_playback_begin(void) {
    fc_bind_speech(UINT32_MAX,0);
    speech.active=0;
    speech.handle=(FcVoiceHandle){0};
    music.playing=0;
    music.voice=fc_reserve_voice();
    if (!music.voice) return;
    music.voice->buffer=fc_pcm_create(FC_MUSIC_RING_BYTES,2,8,14260);
    if (!music.voice->buffer) fc_music_free();
}

void fc_music_free(void) {
    fc_stop_voice(music.voice);
    music.voice=NULL;
    music.playing=0;
}

int fc_music_volume(void) { return music.volume; }

static void apply_music_volume(void) {
    if (music.playing) fc_voice_levels(music.voice,FC_CENTER_PAN,music.volume);
}

void fc_set_music_volume(int value) {
    music.volume=fc_sound_volume(value);
    apply_music_volume();
}

static void return_packet(void) {
    if (music.packet) {
        fc_stream_return_packet(music.packet);
        music.packet=0;
    }
}

static int refill(void) {
    return_packet();
    if (!music.available) return 0;
    FcMusicPacket next=fc_stream_take_packet();
    if (!next.packet) return 0;
    music.packet=next.packet;
    /* A submitted packet consumes one segment even after upload failure. */
    fc_pcm_upload(music.voice->buffer,music.write,next.data,next.bytes);
    FcMusicWrite step=fc_music_submitted(music.write,music.available);
    music.available=step.available;
    music.write=step.wrap ? 0 : step.offset;
    return 1;
}

int fc_music_start(void) {
    if (!fc_audio_running() || !music.voice) return 0;
    FcAudioBuffer buffer=music.voice->buffer;
    if (music.playing) {
        fc_pcm_stop(buffer);
        return_packet();
        music.playing=0;
    }
    music.available=FC_MUSIC_SEGMENTS;
    music.write=music.previous=0;
    music.ticks=FC_MUSIC_SEGMENT_TICKS;
    if (!refill()) return 0;
    /* Start even when the second prefill finds no source packet. */
    music.playing=1;
    refill();
    int seek=fc_pcm_rewind(buffer);
    int play=fc_pcm_play(buffer,1);
    (void)seek;
    (void)play;
    apply_music_volume();
    return 1;
}

void fc_music_stop(void) {
    if (music.playing && music.voice) fc_pcm_stop(music.voice->buffer);
    music.playing=0;
    return_packet();
    fc_stream_release_music();
}

void fc_music_tick(void) {
    if (!music.playing) return;
    uint32_t actual;
    if (fc_pcm_cursor(music.voice->buffer,&actual)) {
        FcMusicCursor step=fc_music_cursor(music.previous,actual);
        FcMusicCapacity space=fc_music_capacity(music.available,step.consumed);
        music.available=space.clamp ? FC_MUSIC_SEGMENTS : space.value;
        music.previous=actual;
    }
    /* A failed query still gives the FIFO a refill attempt. */
    refill();
}

uint32_t fc_music_queued(void) {
    return (uint32_t)fc_music_queued_ticks(music.available,music.ticks);
}
