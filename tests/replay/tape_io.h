/* .fcr v1. One producer on the game thread. The disk writer owns
 * every stream operation between open and join. A full ring stops recording,
 * preserving all accepted rows. Never block the simulation on filesystem IO. */
#include <string.h>
#include "maps/custom.h"
#include "resources/file_crc.h"
#include "gameplay/missions/mission_slots.h"
#include "ui/profile.h"
#include "replay/replay_library.h"
#include "replay/replay_recording.h"
#include "ui/developer.h"
#include "gameplay/missions/progress_layout.h"
#include "gameplay/player/camera_options.h"
enum { TAPE_LINE=1024, TAPE_QUEUE=2048, TAPE_LIMIT=256*1024*1024 };
#if defined(FC_DESKTOP_PLAYER) && !defined(FC_TAPE_VALIDATE_ONLY)
#include <stdarg.h>
#include <stdbool.h>
void fc_capture_row(uint8_t kind,const char *fields);
void fc_capture_fail(void);
bool fc_capture_active(void);
void fc_record_launch(bool playback,bool forced);
bool fc_record_enabled(void);
void fc_clear_record_error(void);
bool fc_start_recording(uint32_t visit,bool retain);
void fc_end_recording(void);

static void tape_row(char kind,const char *fmt,...) {
    if(!fc_capture_active())return;
    char fields[TAPE_LINE];
    va_list ap;va_start(ap,fmt);
    int len=vsnprintf(fields,sizeof fields,fmt,ap);
    va_end(ap);
    if(len<0 || (size_t)len>=sizeof fields){
        fc_capture_fail();
        return;
    }
    fc_capture_row((uint8_t)kind,fields);
}
#endif

/* Validate all row boundaries, sequencing and checksums before driving the
 * frontend. Playback accepts initial progress and pre-load mission words,
 * typed input, time, resource batches, seed and modal commands. Observations
 * after initialization never drive playback. */
/* A camera change can affect what the engine simulates, including debris.
   The header holds both players' choices before the mission loads. A Save
   in Pause takes effect on Resume. Older recordings always start with the
   original rules, independent of the settings on the playback machine. */
enum { TAPE_CAMERA_DIGITS=16 };
static inline void tape_encode_cameras(char text[TAPE_CAMERA_DIGITS+1],
                                       const fc_camera_options players[2]){
    for(unsigned i=0;i<2;i++){
        fc_camera_options a=players[i];
        snprintf(text+8*i,9,"%02x%02x%02x%02x",a.start,a.cycle,a.allow_mission,a.last);
    }
}
typedef struct {
    unsigned tick;
    char position[320],rng[48];
} FcReplayEvidence;
typedef struct {
    unsigned rows,tick,clock,delta,a,b,other,value;
    char fields[TAPE_LINE];
    FcReplayEvidence live;
} FcReplayCursor;
_Static_assert(sizeof(FcReplayCursor)==1428,"typed replay cursor");

typedef struct {
    FILE *file;
    FcRecording record;
    FcReplayCursor cursor;
    int loaded,started,finished,close_posted;
    unsigned observed;
} tape_reader;

static inline int tape_scan(tape_reader *r,FILE *file,fc_replay_details *details,fc_watch_timeline *timeline){
    r->file=file;
    return fc_read_recording(file,&r->record,0,details,timeline);
}

#ifndef FC_TAPE_VALIDATE_ONLY
static const char *tape_fields(const tape_reader *r){return r->cursor.fields;}

_Static_assert(sizeof(tape_reader)==3808,"replay reader");
int fc_play_command(tape_reader *source,uint8_t command);
static tape_reader reader;
uint32_t fc_observe_recording(uint32_t tick,uint32_t flags,uint32_t last_id,FcReplayEvidence *viewer);
/* Attachment owns even rejected files. A scan does not advance playback. */
bool fc_attach_replay(tape_reader *,FILE *,fc_watch_timeline *);
bool fc_check_footer(tape_reader *,unsigned,const char *,bool);
static int tape_read_stream(FILE *file,fc_watch_timeline *timeline){
    return fc_attach_replay(&reader,file,timeline);
}
static int tape_read_header(const char *file){
    return tape_read_stream(fopen(file,"rb"),NULL);
}
static const char *tape_next(char wanted){
    int status=fc_play_command(&reader,(uint8_t)wanted);
    if(status<0)fc_player_fatal("replay assist failed at %u",reader.cursor.tick);
    if(!status)fc_player_fatal("replay order mismatch at %u expected %c",reader.cursor.rows,wanted);
    return tape_fields(&reader);
}
static const char *tape_expect_end(unsigned tick,const char *reason,int pause){
    if(!fc_check_footer(&reader,tick,reason,pause!=0))
        fc_player_fatal("invalid replay footer at %u",tick);
    return tape_fields(&reader);
}
#endif
