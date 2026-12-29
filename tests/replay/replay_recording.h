#ifndef FC_REPLAY_RECORDING_H
#define FC_REPLAY_RECORDING_H
#include "gameplay/missions/progress_layout.h"
#include "gameplay/player/camera_options.h"
#include "replay_bookmarks.h"
#include "core/play_session.h"

/* A scan only publishes a complete plan. The cursor and mutable playback
   state stay separate so the browser cannot accidentally advance either. */
typedef struct {
    fc_camera_options cameras[2];
    uint32_t carry[8];
    unsigned ticks,states,map_clocks,batch_count,close_tick;
    uint8_t close_in_pause,complete,assisted,custom,pads,spawns,debris,has_cameras,has_carry,ballot;
    char close_reason[13];
    uint8_t progress[FC_SAVE_BYTES];
    char archive[16],sha[65],exe[65];
    uint8_t batches[2048];
} FcRecording;

typedef struct {
    FcBoundary boundary;
    uint32_t consumed,observed;
    uint8_t started,running,finished,following,posted;
} FcPlayback;
_Static_assert(sizeof(FcPlayback)==32 && sizeof(FcBoundary)==16,"replay boundary");
int fc_replay_close(const FcRecording *record,FcPlayback state,int in_pause);
enum { FC_STOPPED=0,FC_EXPECT_FOOTER=1,FC_POSTED=2,FC_INCOMPLETE=-1,FC_WRONG_BOUNDARY=-2 };
int fc_replay_finish(const FcRecording *record,FcPlayback state,const char *reason,int paused,int watching,int stopping);

typedef struct {
    uint8_t progress[FC_SAVE_BYTES];
    fc_camera_options cameras[2];
    uint8_t assisted,custom,linked;
} FcRecordingStart;
_Static_assert(sizeof(FcRecordingStart)==79,"recording setup");
void fc_snapshot_initial(uint8_t out[FC_SAVE_BYTES],int replaying);
void fc_restore_recording(const FcRecording *record);
int fc_recording_fields(const FcRecordingStart *stage,const FcRecording *source,char out[384]);

typedef struct { uint32_t delivered,deferred; } FcLoadCounts;
void fc_start_recorded_load(const FcRecording *header);
FcLoadCounts fc_end_recorded_load(void);
void fc_record_events(uint32_t tick,int writing,int pads);

_Static_assert(sizeof(FcRecording)==2348,"replay metadata");
_Static_assert(sizeof(fc_watch_timeline)==16048,"seek index");
_Static_assert(sizeof(fc_replay_entry)==(sizeof(wchar_t)==2?760:1272),"catalog entry");
_Static_assert(sizeof(fc_replay_mark)==280 && sizeof(fc_replay_details)==35864,"replay notes");

int fc_read_recording(FILE *file,FcRecording *out,int header_only,
                      fc_replay_details *details,fc_watch_timeline *timeline);

#endif
