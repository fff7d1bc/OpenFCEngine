/* Music uses two four-slot packet queues. The playback device holds at
   most one source packet and plays from a separate nine-segment ring.
   All positions are bytes unless the field name says otherwise. */
#ifndef FC_NATIVE_MUSIC_H
#define FC_NATIVE_MUSIC_H
#include <stdint.h>

enum {
    FC_MUSIC_SLOTS=4, FC_MUSIC_CHUNK_BYTES=0x6000, FC_MUSIC_HEADER_BYTES=28,
    FC_MUSIC_SEGMENT_BYTES=0x5fc0, FC_MUSIC_SEGMENTS=9,
    FC_MUSIC_RING_BYTES=FC_MUSIC_SEGMENT_BYTES*FC_MUSIC_SEGMENTS,
    FC_MUSIC_SEGMENT_TICKS=515, FC_MUSIC_PREFILL=2, FC_MUSIC_READY_TICKS=550
};

enum FcStreamPhase {
    FC_STREAM_OFF, FC_STREAM_PLAYING, FC_STREAM_SPEECH,
    FC_STREAM_PRIMING, FC_STREAM_RESUMING
};

typedef struct {
    uint32_t previous_segment, wrapped_segments, consumed;
} FcMusicCursor;

/* Compare the byte positions before the division. Even a one-byte step
   backwards within one segment counts as a wrap. An invalid previous
   byte position retains the original 32-bit subtraction. */
static inline FcMusicCursor fc_music_cursor(uint32_t previous,uint32_t now) {
    uint32_t segment=previous/FC_MUSIC_SEGMENT_BYTES;
    int wrapped=now<previous;
    FcMusicCursor move={
        .previous_segment=wrapped?0:segment,
        .wrapped_segments=wrapped?FC_MUSIC_SEGMENTS-segment:0
    };
    move.consumed=now/FC_MUSIC_SEGMENT_BYTES-move.previous_segment+move.wrapped_segments;
    return move;
}

/* Publish each raw count first. A clamp or wrap requires a second write. */
typedef struct { uint32_t value; int clamp; } FcMusicCapacity;
static inline FcMusicCapacity fc_music_capacity(uint32_t available,uint32_t consumed) {
    uint32_t total=available+consumed;
    return (FcMusicCapacity){total,total>FC_MUSIC_SEGMENTS};
}

typedef struct { uint32_t offset, available; int wrap; } FcMusicWrite;
/* Called after an attempted upload, including a failed upload. Starvation
   leaves both values alone. */
static inline FcMusicWrite fc_music_submitted(uint32_t offset,uint32_t available) {
    uint32_t next=offset+FC_MUSIC_SEGMENT_BYTES;
    return (FcMusicWrite){next,available-1,next>=FC_MUSIC_RING_BYTES};
}

static inline int64_t fc_music_queued_ticks(uint32_t available,uint32_t ticks) {
    return (int64_t)(int32_t)(FC_MUSIC_SEGMENTS-available)*(int32_t)ticks;
}

static inline uint32_t fc_music_payload_size(uint32_t packet_bytes) {
    return packet_bytes-FC_MUSIC_HEADER_BYTES;
}

/* A consumer wraps on an overshoot. Only exact track end restarts the
   interrupted read, and only after checking the live flag. */
static inline int fc_music_wrap_sequence(uint32_t next,uint16_t count) {
    return next>=count;
}
static inline int fc_music_track_end(uint32_t next,uint16_t count) {
    return next==count;
}
static inline int fc_music_wrap_slot(uint32_t next) {
    return (int32_t)next>=FC_MUSIC_SLOTS;
}

static inline int fc_music_accepts(uint32_t phase) {
    return phase!=FC_STREAM_OFF && phase!=FC_STREAM_SPEECH;
}

static inline int fc_music_waiting(uint32_t phase) {
    return phase==FC_STREAM_PRIMING || phase==FC_STREAM_RESUMING;
}
static inline int fc_music_can_start(uint32_t offered) {
    return offered>=FC_MUSIC_PREFILL;
}

typedef struct { enum FcStreamPhase phase; int clear_prefill; } FcMusicResume;
static inline FcMusicResume fc_music_resume(uint32_t phase) {
    return phase ? (FcMusicResume){FC_STREAM_RESUMING,0}
                 : (FcMusicResume){FC_STREAM_PRIMING,1};
}
static inline uint32_t fc_music_position(uint32_t data_base,uint32_t sequence) {
    return data_base+sequence*FC_MUSIC_CHUNK_BYTES;
}

#endif
