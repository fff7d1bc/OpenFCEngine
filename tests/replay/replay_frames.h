#ifndef FC_REPLAY_FRAMES_H
#define FC_REPLAY_FRAMES_H

#include "rendering/scene_data.h"

enum { FC_REPLAY_RECENT_UNITS=10*300 };
typedef struct fc_replay_frames fc_replay_frames;
typedef struct fc_replay_picture {
    unsigned tick;
    unsigned previous;             /* complete picture before tick, even if evicted */
    uint64_t elapsed;              /* recorded clock, 300 units per second */
    const hd_camera *main,*left;   /* single camera or a complete right/left pair */
    const uint8_t *classic;         /* alternatively, 640 x 480 RGB565, pitch 1280 */
} fc_replay_picture;

/* The byte budget includes the cache itself and all retained allocations.
   Start a fresh cache when the decoder or its texture revisions reset. */
fc_replay_frames *fc_replay_frames_create(size_t byte_limit);
void fc_replay_frames_destroy(fc_replay_frames *frames);
size_t fc_replay_frames_bytes(const fc_replay_frames *frames);

/* Supply complete pictures in tick order. Multiple ticks can share a clock
   reading. A repeated submission of the latest tick is harmless. The cache
   copies the decoder data and retains only sheet IDs for preloaded art.
   On failure discard the cache. An incomplete frame is never published. */
int fc_replay_frames_push(fc_replay_frames *frames,const fc_replay_picture *picture);

/* Both queries require an exact tick. Next skips inputs without a picture.
   Returned data belongs to the cache until the next push or destruction. */
const fc_replay_picture *fc_replay_frames_find(const fc_replay_frames *frames,unsigned tick);
const fc_replay_picture *fc_replay_frames_next(const fc_replay_frames *frames,unsigned tick);

#endif
