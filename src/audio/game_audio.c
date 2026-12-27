/* The game clock admits sounds and repositions voices. The mixer advances
   samples independently, including while a frame is delayed. */
#include "game_audio.h"
#include "audio_world.h"
#include "playback.h"
#include "resources/game_stream.h"
#include "math/native_geometry.h"
#ifdef FC_DESKTOP_PLAYER
#include "core/play_session.h"
#endif
#include <stddef.h>

enum { ACTOR_SOUNDS=30 };

typedef struct {
    uint8_t gain,pan,positioned;
    FcAudioPoint delta[2];
} SoundLevels;

typedef struct ActorSound ActorSound;
struct ActorSound {
    ActorSound *next,*prev;
    uint32_t owner,priority;
    FcSample *sample;
    FcAudioPoint position;
    SoundLevels levels;
    FcVoice *voice;
};

typedef struct {
    uint32_t remaining,deferral;
    FcSample *sample;
    FcVoiceHandle handle;
} RepeatChannel;

typedef struct {
    FcVoice *voice;
    uint32_t selector,event;
    int requested,playing;
} PlayerLoop;

static struct {
    int running,enabled;
    int effects,movie;
    uint32_t previous;
    unsigned listeners;
    uint32_t pose[2][4];
    PlayerLoop loop[2];
    RepeatChannel channels[2][FC_SOUND_PER_PLAYER];
    ActorSound rows[ACTOR_SOUNDS],*free,*first,*last;
} scene;

int fc_audio_running(void) { return scene.running; }
int fc_effects_volume(void) { return scene.effects; }
int fc_movie_volume(void) { return scene.movie; }

void fc_set_effects_volume(int value) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_effects(value);
#endif
    scene.effects=fc_sound_volume(value);
}

void fc_set_movie_volume(int value) {
    scene.movie=fc_sound_volume(value);
}

void fc_set_listener(unsigned slot,const volatile uint32_t point[3],uint32_t heading) {
    if (slot<2) fc_listener_pose(point,heading,scene.pose[slot]);
}

static uint32_t distance_to(FcAudioPoint *delta,FcAudioPoint point,unsigned slot) {
    delta->x=point.x-scene.pose[slot][0];
    delta->z=point.z-scene.pose[slot][2];
    return fc_distance_value(fc_distance2(delta->x,delta->z));
}

static int prepare(SoundLevels *levels,FcAudioPoint point,uint32_t actor) {
    FcAudioView view=fc_audio_current_view();
    unsigned count=view.one_listener ? 1 : scene.listeners;
    levels->positioned=1;
    levels->gain=scene.effects;
    levels->pan=FC_CENTER_PAN;
    if (!point.x && !point.z) {
        if (count==2 && actor) {
            uint8_t side=fc_audio_side(actor);
            if (side<2) levels->pan=side ? 127 : 0;
        }
        return 1;
    }
    if (count!=1 && count!=2) return 1;
    unsigned slot=view.one_listener ? view.selected : 0;
    uint32_t first=distance_to(&levels->delta[0],point,slot);
    uint32_t second=count==2 ? distance_to(&levels->delta[1],point,1) : FC_HEARING_RADIUS;
    if ((int32_t)first>=FC_HEARING_RADIUS && (int32_t)second>=FC_HEARING_RADIUS) {
        levels->gain=0;
        return 0;
    }
    levels->gain=fc_sound_level(first,scene.effects,count==2).volume;
    if (count==2) {
        uint32_t other=fc_sound_level(second,scene.effects,1).volume;
        if (other>levels->gain) levels->gain=other;
    }
    levels->positioned=0;
    return 1;
}

/* Rank before panning. A source below the budget does not need a rotation. */
static void position(SoundLevels *levels) {
    if (levels->positioned) return;
    FcAudioView view=fc_audio_current_view();
    unsigned slot=view.one_listener ? view.selected : 0;
    uint32_t x=fc_audio_rotated_x(levels->delta[0],scene.pose[slot][3]);
    if (!view.one_listener && scene.listeners==2) {
        uint32_t other=fc_audio_rotated_x(levels->delta[1],scene.pose[1][3]);
        FcSplitPan pan=fc_sound_pan(x,other);
        levels->pan=fc_sound_volume(pan.left+pan.right);
    } else {
        levels->pan=fc_sound_volume((int32_t)fc_shift_signed(x,10)+64);
    }
    levels->positioned=1;
}

void fc_speech_levels(uint32_t actor,uint8_t *gain,uint8_t *pan) {
    SoundLevels levels;
    if (prepare(&levels,fc_audio_position(actor),0)) {
        position(&levels);
        unsigned value=levels.gain+(levels.gain>>2)+(levels.gain>>1);
        unsigned limit=fc_audio_pool.duck ? 63 : 127;
        levels.gain=value>limit ? limit : value;
    }
    *gain=levels.gain;
    *pan=levels.pan;
}

static int opposite(uint32_t actor) {
    FcAudioView view=fc_audio_current_view();
    return actor && view.one_listener && fc_audio_side(actor)!=view.selected;
}

static FcAudioPoint origin(uint32_t actor) {
    return opposite(actor) ? fc_audio_position(actor) : (FcAudioPoint){0};
}

static FcVoice *start(FcSample *sample,FcAudioPoint point,uint32_t actor,
                      unsigned kind,FcVoice *reserved) {
    SoundLevels levels;
    if (!sample || !sample->count || !prepare(&levels,point,actor)) return NULL;
    FcVoice *voice=reserved ? reserved : fc_take_voice(levels.gain,sample->priority,kind,sample);
    if (!voice) return NULL;
    position(&levels);
    if (fc_play_variant(sample,voice,levels.pan,levels.gain)) return voice;
    if (!reserved) fc_stop_voice(voice);
    return NULL;
}

static void play_prefix(FcSample *sample,FcAudioPoint point,uint32_t actor) {
    if (sample->prefix<FC_SOUND_GROUPS && scene.running)
        start(&fc_audio_pool.samples[sample->prefix],point,actor,FC_VOICE_TRANSIENT,NULL);
}

static FcVoice *play_event(uint32_t event,uint32_t actor) {
    if (!scene.running) return NULL;
    if (opposite(actor) && (event==7 || event==8 || event==13 || event==14)) return NULL;
    return start(fc_sample_lookup(event,0),origin(actor),actor,FC_VOICE_TRANSIENT,NULL);
}

void fc_sound_event(uint32_t event,uint32_t actor) {
    play_event(event,actor);
}

void fc_sound_point(uint32_t event,uint32_t x,uint32_t z) {
    if (scene.running)
        start(fc_sample_lookup(event,0),(FcAudioPoint){x,z},0,FC_VOICE_TRANSIENT,NULL);
}

void fc_repeat_sound(uint32_t actor,uint32_t event) {
    unsigned player=fc_audio_side(actor);
    if (player>=2) return;
    FcSample *sample=fc_sample_lookup(event,1);
    if (!sample) return;
    RepeatChannel *vacancy=NULL;
    for (unsigned i=0;i<FC_SOUND_PER_PLAYER;i++) {
        RepeatChannel *channel=&scene.channels[player][i];
        if (channel->remaining && channel->sample==sample) {
            if (!channel->handle.voice || fc_held_voice(channel->handle)) {
                channel->remaining=FC_SOUND_LIFETIME;
                channel->deferral=1;
                return;
            }
            channel->remaining=0;
        }
        if (!channel->remaining && !vacancy) vacancy=channel;
    }
    if (!vacancy) return;
    FcAudioPoint point=origin(actor);
    FcVoice *voice=scene.running ? start(sample,point,actor,FC_VOICE_SPATIAL,NULL) : NULL;
    /* Only a nonzero opposite-view X keeps a failed request eligible
       for retry. Its one-shot prefix is still an independent sound. */
    if (!voice && !point.x) return;
    *vacancy=(RepeatChannel){FC_SOUND_LIFETIME,1,sample,fc_hold_voice(voice)};
    play_prefix(sample,point,actor);
}

static void tick_channel(RepeatChannel *channel,unsigned player,uint32_t elapsed) {
    if (!channel->remaining) return;
    FcSoundChannelStep step=fc_sound_channel_step(channel->remaining,channel->deferral,elapsed);
    channel->remaining=step.expired ? 0 : step.remaining;
    channel->deferral=step.deferral;
    if (step.expired) {
        fc_stop_voice(fc_held_voice(channel->handle));
        return;
    }
    FcAudioView view=fc_audio_current_view();
    if (!view.one_listener || view.selected==player) return;
    uint32_t actor=fc_audio_player(player);
    FcAudioPoint point=fc_audio_position(actor);
    FcVoice *voice=fc_held_voice(channel->handle);
    if (voice) {
        SoundLevels levels;
        if (prepare(&levels,point,0)) {
            position(&levels);
            fc_voice_levels(voice,levels.pan,levels.gain);
            return;
        }
        fc_stop_voice(voice);
        voice=NULL;
    } else voice=start(channel->sample,point,actor,FC_VOICE_SPATIAL,NULL);
    channel->handle=fc_hold_voice(voice);
    if (!voice) channel->remaining=0;
}

static void begin_loop(PlayerLoop *loop,uint32_t event,FcAudioPoint point,uint32_t actor) {
    FcSample *sample=fc_sample_lookup(event,1);
    FcVoice *voice=start(sample,point,actor,FC_VOICE_SPATIAL,loop->voice);
    if (voice) play_prefix(sample,point,actor);
    /* Latch the request even if it is inaudible in this view. */
    loop->event=event;
    loop->requested=1;
    loop->playing=voice!=NULL;
}

static void transient_step(uint32_t event,uint32_t actor) {
    FcVoice *voice=play_event(event,actor);
    if (voice) voice->priority-=100;
}

void fc_sound_loop(uint32_t command,uint32_t actor) {
    if (!(command&0x20)) return;
    unsigned player=fc_audio_side(actor);
    if (player>=2) return;
    PlayerLoop *loop=&scene.loop[player];
    unsigned selector=command&7;
    if (loop->requested) {
        if (loop->selector==selector) transient_step(loop->selector+56,actor);
        else {
            play_event(loop->selector+50,actor);
            fc_stop_sample(loop->voice);
            loop->requested=0;
        }
    }
    if (selector==7 || loop->requested) return;
    loop->selector=selector;
    if (selector==6) transient_step(61,actor);
    else begin_loop(loop,selector+34,origin(actor),actor);
}

void fc_follow_sound(uint32_t event,uint32_t actor) {
    unsigned player=fc_audio_side(actor);
    if (player>=2) return;
    PlayerLoop *loop=&scene.loop[player];
    if (event==loop->selector) return;
    if (loop->requested) {
        fc_stop_sample(loop->voice);
        loop->requested=0;
    }
    loop->selector=event;
    if (event!=FC_SOUND_UNASSIGNED) begin_loop(loop,event,origin(actor),actor);
}

static void tick_loop(void) {
    FcAudioView view=fc_audio_current_view();
    if (!view.one_listener) return;
    unsigned player=view.selected^1;
    PlayerLoop *loop=&scene.loop[player];
    if (!loop->requested) return;
    uint32_t actor=fc_audio_player(player);
    FcAudioPoint point=fc_audio_position(actor);
    SoundLevels levels;
    if (!prepare(&levels,point,0)) {
        if (loop->playing) fc_stop_sample(loop->voice);
        loop->playing=0;
    } else if (loop->playing) {
        position(&levels);
        fc_voice_levels(loop->voice,levels.pan,levels.gain);
    } else begin_loop(loop,loop->event,point,actor);
}

static void reset_actor_sounds(void) {
    scene.first=scene.last=NULL;
    scene.free=scene.rows;
    for (unsigned i=0;i<ACTOR_SOUNDS;i++) {
        ActorSound *row=&scene.rows[i];
        row->owner=UINT32_MAX;
        row->next=i+1<ACTOR_SOUNDS ? row+1 : NULL;
    }
}

static void rank(ActorSound *row) {
    ActorSound *before=scene.last,*after=NULL;
    if (row->priority) {
        after=scene.first;
        before=NULL;
        while (after && (int32_t)row->priority<=(int32_t)after->priority) {
            before=after;
            after=after->next;
        }
    }
    row->prev=before;
    row->next=after;
    if (before) before->next=row;
    else scene.first=row;
    if (after) after->prev=row;
    else scene.last=row;
}

int fc_add_actor_sound(uint32_t event,uint32_t owner,uint32_t x,uint32_t z) {
    FcSample *sample=fc_sample_lookup(event,1);
    ActorSound *row=scene.free;
    if (!sample || !row) return -1;
    scene.free=row->next;
    row->sample=sample;
    row->priority=0;
    row->owner=owner;
    row->position=(FcAudioPoint){x,z};
    row->voice=NULL;
    rank(row);
    return (int)(row-scene.rows);
}

void fc_move_actor_sound(int index,uint32_t x,uint32_t z) {
    if ((unsigned)index<ACTOR_SOUNDS) scene.rows[index].position=(FcAudioPoint){x,z};
}

int fc_actor_sound_priority(int index) {
    return (unsigned)index<ACTOR_SOUNDS && scene.rows[index].owner!=UINT32_MAX &&
           scene.rows[index].priority!=0;
}

void fc_stop_actor_sound(int index) {
    if ((unsigned)index>=ACTOR_SOUNDS) return;
    ActorSound *row=&scene.rows[index];
    if (row->owner==UINT32_MAX) return;
    row->owner=UINT32_MAX;
    fc_stop_voice(row->voice);
    if (row->prev) row->prev->next=row->next;
    else scene.first=row->next;
    if (row->next) row->next->prev=row->prev;
    else scene.last=row->prev;
    row->next=scene.free;
    scene.free=row;
}

static int start_actor_sound(ActorSound *row) {
    SoundLevels *levels=&row->levels;
    FcVoice *voice=fc_take_voice(levels->gain,row->sample->priority,FC_VOICE_SPATIAL,row->sample);
    if (!voice) return 0;
    voice->owner=&row->voice;
    row->voice=voice;
    position(levels);
    if (!fc_play_variant(row->sample,voice,levels->pan,levels->gain)) {
        fc_stop_voice(voice);
        return 0;
    }
    play_prefix(row->sample,row->position,0);
    return 1;
}

static void tick_actor_sounds(void) {
    if (!scene.enabled) return;
    /* Stable insertion from the previous tail reverses ties on each pass. */
    ActorSound *row=scene.last;
    scene.first=scene.last=NULL;
    while (row) {
        ActorSound *previous=row->prev;
        row->priority=prepare(&row->levels,row->position,0)
                      ? fc_voice_priority(row->levels.gain,row->sample->priority) : 0;
        rank(row);
        row=previous;
    }
    unsigned used=0;
    for (row=scene.first;row;row=row->next) {
        if (used>=FC_SOUND_BUDGET || !row->priority) fc_stop_voice(row->voice);
        else if (row->voice) {
            ++used;
            position(&row->levels);
            fc_voice_levels(row->voice,row->levels.pan,row->levels.gain);
            fc_voice_rescore(row->voice,row->priority);
        } else used+=start_actor_sound(row);
    }
}

void fc_audio_tick(unsigned listeners) {
    scene.listeners=listeners;
    if (!scene.running) return;
    uint32_t now=fc_audio_now();
    uint32_t elapsed=fc_sound_elapsed(now,scene.previous);
    scene.previous=now;
    fc_speech_tick();
    fc_stream_watch();
    for (unsigned player=0;player<2;player++)
        for (unsigned i=0;i<FC_SOUND_PER_PLAYER;i++)
            tick_channel(&scene.channels[player][i],player,elapsed);
    tick_loop();
    fc_music_tick();
    /* Age in place. A voice whose score passes zero stays linked. */
    for (FcVoice *v=fc_audio_pool.lanes[FC_VOICE_TRANSIENT];v;v=v->lane.next)
        if ((int32_t)v->priority>0) v->priority-=elapsed;
    tick_actor_sounds();
}

static void flush(FcVoice *protected) {
    scene.enabled=0;
    if (!protected) fc_speech_stop();
    fc_music_stop();
    for (unsigned i=0;i<2;i++) {
        uint32_t actor=fc_audio_player(i);
        if (actor) fc_sound_loop(39,actor);
    }
    while (fc_audio_pool.lanes[FC_VOICE_TRANSIENT])
        fc_stop_voice(fc_audio_pool.lanes[FC_VOICE_TRANSIENT]);
    FcVoice *voice=fc_audio_pool.lanes[FC_VOICE_SPATIAL];
    while (voice) {
        FcVoice *next=voice->lane.next;
        if (voice!=protected) fc_stop_voice(voice);
        voice=next;
    }
}

void fc_enable_sound(int enabled) {
    if (enabled) {
        scene.enabled=1;
        fc_stream_resume(1);
    } else flush(NULL);
}

void fc_clear_sound(void) {
    FcVoice *held=NULL;
    if (fc_speech_active() && !fc_speech_matches(fc_stream_speech_key()))
        held=fc_speech_voice();
    flush(held);
}

void fc_reset_samples(void) {
    if (scene.running) fc_samples_clear();
    fc_audio_release_catalogues();
    fc_samples_reset();
    fc_audio_pool.next_prefix=100;
}

/* Menu transitions leave the SDL device available for buttons and movies. */
void fc_game_audio_end(void) {
    if (!scene.running) return;
    fc_music_free();
    fc_enable_sound(0);
    fc_reset_samples();
    scene.running=0;
}

void fc_game_audio_begin(void) {
    fc_game_audio_end();
    fc_audio_forget_catalogues();
    if (!fc_mixer_open()) return;
    scene.listeners=0;
    fc_set_effects_volume(127);
    fc_set_music_volume(127);
    fc_set_movie_volume(127);
    fc_voice_pool_begin();
    reset_actor_sounds();
    for (unsigned i=0;i<2;i++) {
        for (unsigned j=0;j<FC_SOUND_PER_PLAYER;j++) scene.channels[i][j].remaining=0;
        scene.loop[i].voice=fc_reserve_voice();
        scene.loop[i].requested=0;
    }
    scene.enabled=0;
    scene.running=1;
    fc_playback_begin();
}
