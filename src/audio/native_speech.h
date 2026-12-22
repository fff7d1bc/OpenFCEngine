/* Speech and its optional portrait share a completion byte. Speech
   replacement and music resumption use two other, independent flags. */
#ifndef FC_NATIVE_SPEECH_H
#define FC_NATIVE_SPEECH_H
#include <stdint.h>

enum {
    FC_SPEECH_IMAGE=2, FC_SPEECH_READY=4, FC_SPEECH_FINISHED=8,
    FC_SPEECH_VOICE=0x10, FC_SPEECH_PORTRAIT=0x20, FC_SPEECH_LOADING=0x40,
    FC_SPEECH_PLAYING=FC_SPEECH_VOICE|FC_SPEECH_PORTRAIT,
    FC_SPEECH_BUSY=FC_SPEECH_PLAYING|FC_SPEECH_LOADING,
    FC_SPEECH_CAPACITY=8, FC_SPEECH_TIMEOUT=3000
};

/* Finish in two writes when both components have stopped. The value in
   cleared must also be stored when it already equals the current flags. */
typedef struct { uint8_t cleared; int finish; } FcSpeechRelease;
static inline FcSpeechRelease fc_speech_release(uint8_t state,uint8_t part) {
    uint8_t cleared=state&~part;
    return (FcSpeechRelease){cleared,!(cleared&FC_SPEECH_PLAYING)};
}
static inline uint8_t fc_speech_interrupted(uint8_t state) {
    return (state&~FC_SPEECH_PORTRAIT)|FC_SPEECH_FINISHED;
}
static inline uint8_t fc_speech_loaded(uint8_t state) {
    return (state&~FC_SPEECH_LOADING)|FC_SPEECH_READY;
}

/* A finished line can still be resident. Wait for the voice, portrait
   and loader to stop before binding the next request. Only then can we
   identify the current stream. A repeat keeps READY and the same data. */
static inline int fc_speech_idle(uint8_t state) {
    return !(state&FC_SPEECH_BUSY);
}
static inline int fc_speech_reuses_stream(uint32_t requested,uint32_t current) {
    return requested==current;
}
static inline uint8_t fc_speech_restarted(uint8_t state) {
    return state&~FC_SPEECH_FINISHED;
}

enum FcSpeechFrame { FC_SPEECH_EMPTY, FC_SPEECH_START, FC_SPEECH_ADVANCE };
static inline enum FcSpeechFrame fc_speech_frame(uint8_t flags) {
    if (!(flags&FC_SPEECH_READY) || (flags&FC_SPEECH_FINISHED)) return FC_SPEECH_EMPTY;
    return (flags&FC_SPEECH_PLAYING)?FC_SPEECH_ADVANCE:FC_SPEECH_START;
}

enum FcSpeechAdmission { FC_SPEECH_REJECT, FC_SPEECH_NEEDS_IDLE, FC_SPEECH_APPEND, FC_SPEECH_INTERRUPT };
/* Skip the stream state read entirely for a forced request or a busy
   queue. This preserves delivery order if a worker updates the flags. */
static inline enum FcSpeechAdmission fc_speech_actor(int16_t queued,int forced) {
    if (forced) return queued>0?FC_SPEECH_INTERRUPT:FC_SPEECH_APPEND;
    return queued>0?FC_SPEECH_REJECT:FC_SPEECH_NEEDS_IDLE;
}

enum FcSpeechPriority { FC_SPEECH_ORDINARY, FC_SPEECH_REPLACE, FC_SPEECH_STOP };
static inline enum FcSpeechPriority fc_speech_priority(int16_t queued,uint8_t state) {
    if (queued<=0 && fc_speech_idle(state)) return FC_SPEECH_ORDINARY;
    return (state&FC_SPEECH_LOADING)?FC_SPEECH_REPLACE:FC_SPEECH_STOP;
}

static inline uint32_t fc_speech_tail(uint16_t first,uint32_t count) {
    return (first+count)&(FC_SPEECH_CAPACITY-1);
}
static inline uint32_t fc_speech_previous(int16_t first) {
    return first>0?(uint32_t)(first-1):FC_SPEECH_CAPACITY-1;
}
static inline int fc_speech_room(int16_t count) {
    return count<FC_SPEECH_CAPACITY;
}

/* Speech device expiry uses signed comparisons against an inclusive
   interval. A zero end time has a separate live-device path. */
enum FcSpeechTime { FC_SPEECH_PAST, FC_SPEECH_CURRENT, FC_SPEECH_FAR };
static inline enum FcSpeechTime fc_speech_time(uint32_t end,uint32_t now) {
    if ((int32_t)end>(int32_t)(now+FC_SPEECH_TIMEOUT)) return FC_SPEECH_FAR;
    return (int32_t)end<(int32_t)now?FC_SPEECH_PAST:FC_SPEECH_CURRENT;
}
static inline int fc_speech_watchdog(uint32_t deadline,uint32_t now) {
    return (int32_t)deadline<(int32_t)now;
}

#endif
