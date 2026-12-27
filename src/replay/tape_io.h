/* .fcr v1. One producer on the game thread. The disk writer owns
 * every stream operation between open and join. A full ring stops recording,
 * preserving all accepted rows. Never block the simulation on filesystem IO. */
#include <string.h>
#include "maps/custom.h"
#include "resources/file_crc.h"
#include "gameplay/missions/mission_slots.h"
#include "ui/profile.h"
#include "replay_library.h"
#include "replay_bookmarks.h"
#include "ui/developer.h"
#include "gameplay/missions/progress_layout.h"
#include "gameplay/player/camera_options.h"
enum { TAPE_LINE=1024, TAPE_QUEUE=2048, TAPE_LIMIT=256*1024*1024 };
#if defined(FC_DESKTOP_PLAYER) && !defined(FC_TAPE_VALIDATE_ONLY)
#include <stdarg.h>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#include <windows.h>
#include "platform/win_output.h"
#include "replay_retention.h"
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#endif
/* A failed write can strand the queued rows and the last batch buffered
   by stdio. Keep their end offsets until the writer has been joined. */
enum { TAPE_FLUSH_ROWS=64, TAPE_ENDS=TAPE_QUEUE+TAPE_FLUSH_ROWS };
static struct {
    SDL_Thread *thread;
    SDL_Semaphore *ready;
    SDL_AtomicInt head,tail,done,failed;
    FILE *stream;
    unsigned n,bytes,ends[TAPE_ENDS];
#ifdef _WIN32
    uint64_t retention;
#endif
    char path[256],rows[TAPE_QUEUE][TAPE_LINE];
} writer;
static int SDLCALL tape_write_thread(void *unused) {
    (void)unused;
    int tail=0;
    while(1){
        SDL_WaitSemaphore(writer.ready);
        if(tail==SDL_GetAtomicInt(&writer.head)){
            if(SDL_GetAtomicInt(&writer.done)) break;
            continue;
        }
        if(fputs(writer.rows[tail],writer.stream)<0 || (!(tail%TAPE_FLUSH_ROWS) && fflush(writer.stream))){
            SDL_SetAtomicInt(&writer.failed,1);
            return 1;
        }
        tail=(tail+1)%TAPE_QUEUE;
        SDL_SetAtomicInt(&writer.tail,tail);
    }
    return 0;
}
static void tape_row(char kind,const char *fmt,...) {
    if(!writer.thread || SDL_GetAtomicInt(&writer.failed)) return;
    int head=SDL_GetAtomicInt(&writer.head),next=(head+1)%TAPE_QUEUE;
    if(next==SDL_GetAtomicInt(&writer.tail)) goto fail;
    char *buf=writer.rows[head], *body=buf+9;
    int n=snprintf(body,40,"%c n=%u ",kind,writer.n);
    va_list ap;va_start(ap,fmt);
    int len=vsnprintf(body+n,TAPE_LINE-10-n,fmt,ap);
    va_end(ap);
    if(len<0 || len>=TAPE_LINE-10-n) goto fail;
    unsigned bytes=writer.bytes+(unsigned)(len+n+10);
    if(bytes>TAPE_LIMIT) goto fail;
    snprintf(buf,10,"%08x",fc_file_crc32(body,n+len));
    buf[8]=' ';body[n+len]='\n';body[n+len+1]=0;
    writer.bytes=bytes;
    writer.ends[writer.n%TAPE_ENDS]=bytes;
    writer.n++;
    SDL_SetAtomicInt(&writer.head,next);
    SDL_SignalSemaphore(writer.ready);
    return;
fail:
    SDL_SetAtomicInt(&writer.failed,1);
    fprintf(stderr,"recording stopped at row=%u (capacity or disk error)\n",writer.n);
}
static int tape_last_failure;
static void tape_stop_writer(void){
    if(!writer.stream) return;
    int io_error=0;
    if(writer.thread) {
        SDL_SetAtomicInt(&writer.done,1);
        SDL_SignalSemaphore(writer.ready);
        SDL_WaitThread(writer.thread,&io_error);
    }
    if(writer.ready) SDL_DestroySemaphore(writer.ready);
    if(fflush(writer.stream))io_error=1;
    if(io_error){
        /* Count a partial final write in bytes, never as a complete row.
           Query the original handle before close, without reopening a path. */
#ifdef _WIN32
        long length=_filelength(_fileno(writer.stream));
#else
        struct stat status;
        off_t length=fstat(fileno(writer.stream),&status)?-1:status.st_size;
#endif
        if(length>=0){
            writer.bytes=(unsigned)length;
            while(writer.n && writer.ends[(writer.n-1)%TAPE_ENDS]>writer.bytes)--writer.n;
        }else fprintf(stderr,"recording size unavailable, reporting queued rows and bytes\n");
    }
    int failed=io_error || !writer.thread || SDL_GetAtomicInt(&writer.failed);
#ifdef _WIN32
    int status=writer.retention && !failed ?
        fc_retention_close(writer.retention,writer.stream,writer.path,writer.bytes) :
        fclose(writer.stream);
#else
    int status=fclose(writer.stream);
#endif
    failed|=status!=0;
    fprintf(stderr,"recording closed file=%s rows=%u bytes=%u failed=%d\n",writer.path,writer.n,writer.bytes,failed);
    writer.stream=NULL;writer.ready=NULL;writer.thread=NULL;
    tape_last_failure=failed;
}
static int tape_open_writer(const char *root,unsigned visit_id){
#ifdef _WIN32
    SYSTEMTIME now;
    GetSystemTime(&now);
    memset(&writer,0,sizeof writer);
    wchar_t path[FC_OUTPUT_CAP];
    if(!fc_output_path(root,path))return 0;
    if(!CreateDirectoryW(path,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS)return 0;
    DWORD attr=GetFileAttributesW(path);
    if(attr==INVALID_FILE_ATTRIBUTES || (attr&FILE_ATTRIBUTE_REPARSE_POINT) || !(attr&FILE_ATTRIBUTE_DIRECTORY)) return 0;
    int n=snprintf(writer.path,sizeof writer.path,"%s/match-%04u%02u%02u-%02u%02u%02u-%03u-%lu-%u.fcr",
        root,now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond,now.wMilliseconds,
        (unsigned long)GetCurrentProcessId(),visit_id);
    if(n<=0 || (size_t)n>=sizeof writer.path || !fc_output_path(writer.path,path))return 0;
    HANDLE handle=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(handle==INVALID_HANDLE_VALUE)return 0;
    int fd=_open_osfhandle((intptr_t)handle,_O_BINARY|_O_WRONLY);
    if(fd<0) {CloseHandle(handle);return 0;}
    writer.stream=_fdopen(fd,"wb");
    if(!writer.stream){_close(fd);return 0;}
#else
    memset(&writer,0,sizeof writer);
    if(mkdir(root,0700) && errno!=EEXIST)return 0;
    int dir=open(root,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(dir<0)return 0;
    struct timespec now;
    struct tm utc;
    char stamp[24],leaf[100];
    clock_gettime(CLOCK_REALTIME,&now);
    gmtime_r(&now.tv_sec,&utc);
    strftime(stamp,sizeof stamp,"%Y%m%d-%H%M%S",&utc);
    snprintf(leaf,sizeof leaf,"match-%s-%03ld-%lu-%u.fcr",stamp,now.tv_nsec/1000000,
             (unsigned long)getpid(),visit_id);
    int n=snprintf(writer.path,sizeof writer.path,"%s/%s",root,leaf);
    int flags=O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC;
#ifdef __APPLE__
    flags|=O_EXLOCK|O_NONBLOCK;
#endif
    int fd=n>0 && (size_t)n<sizeof writer.path ?
        openat(dir,leaf,flags,0600) : -1;
    close(dir);
    if(fd<0)return 0;
#ifndef __APPLE__
    if(flock(fd,LOCK_EX|LOCK_NB)){close(fd);return 0;}
#endif
    writer.stream=fdopen(fd,"wb");
    if(!writer.stream){close(fd);return 0;}
#endif
    writer.ready=SDL_CreateSemaphore(0);
    if(writer.ready)writer.thread=SDL_CreateThread(tape_write_thread,"capture",NULL);
    if(!writer.thread){tape_stop_writer();return 0;}
    tape_last_failure=0;
    fprintf(stderr,"recording file=%s\n",writer.path);
    return 1;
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
static int tape_decode_cameras(const char *text,fc_camera_options out[2]){
    if(strspn(text,"0123456789abcdef")!=TAPE_CAMERA_DIGITS)return 0;
    fc_camera_options pair[2];
    for(unsigned i=0;i<2;i++){
        unsigned start,cycle,allow,last;
        if(sscanf(text+8*i,"%2x%2x%2x%2x",&start,&cycle,&allow,&last)!=4)return 0;
        pair[i]=(fc_camera_options){start,cycle,allow,last};
        if(!fc_camera_valid(pair[i]))return 0;
    }
    if(out)memcpy(out,pair,sizeof pair);
    return 1;
}

static int tape_decode_dialog(const char *fields,unsigned tick,fc_camera_options out[2]){
    /* Earlier dialog rows allow zero-padded ticks. */
    unsigned at;
    if(sscanf(fields,"tick=%u",&at)!=1 || at!=tick)return 0;
    const char *action=fields+5+strspn(fields+5,"0123456789");
    if(!strcmp(action," action=leave"))return 1;
    if(strncmp(action," action=resume",14))return 0;
    const char *suffix=action+14;
    if(!*suffix)return 1;
    return !strncmp(suffix," cameras=",9) && strlen(suffix+9)==TAPE_CAMERA_DIGITS &&
           tape_decode_cameras(suffix+9,out);
}

typedef struct {
    FILE *file;
    unsigned rows,tick,clock,delta,a,b,other,samples,map_clocks;
    fc_camera_options cameras[2];
    int has_cameras;
    uint8_t batches[2048];
    unsigned batch_count,batch_index,held,batch_wait;
    char archive[16],sha[65],exe[65],buffer[TAPE_LINE];
    uint8_t progress[FC_SAVE_BYTES];
    uint32_t carry[8];
    int loaded,started,finished,assisted,has_carry,pads,custom,spawns,debris;
    unsigned close_tick,states,observed;
    const char *close_reason;
    int close_in_pause,close_posted;
} tape_reader;
static int tape_read_row(tape_reader *r){
    char *s=r->buffer;
    if(!fgets(s,TAPE_LINE,r->file))return 0;
    size_t len=strlen(s);
    if(len<16 || s[len-1]!='\n' || s[8]!=' ')return -1;
    s[len-1]=0;
    char prefix[40];
    snprintf(prefix,sizeof prefix,"%08x %c n=%u ",fc_file_crc32(s+9,len-10),s[9],r->rows++);
    if(strncmp(s,prefix,strlen(prefix)))return -1;
    return s[9];
}
static const char *tape_fields(const tape_reader *r){return strchr(r->buffer+11,' ')+1;}
static int tape_is_mark(const char *fields){
    const char *kind=strstr(fields," kind=");
    return kind && !strcmp(kind," kind=mark");
}
static int tape_is_map_clock(const char *fields){
    return strstr(fields," kind=map-clock")!=NULL;
}
static int tape_decode_map_clock(const char *fields,unsigned tick,unsigned *clock){
    unsigned at;
    char text[96];
    if(sscanf(fields,"tick=%u kind=map-clock clock=%u",&at,clock)!=2 || at!=tick || !at)return 0;
    snprintf(text,sizeof text,"tick=%u kind=map-clock clock=%u",at,*clock);
    return !strcmp(fields,text);
}
/* A legacy exit footer describes a recording boundary only. It cannot
   attest to the process exit code or a deliberate user action. A new
   paused close has no D command. Older files may have a real D resume,
   which must still be consumed in the original dialog. */
static int tape_decode_end(tape_reader *r,const char *fields,unsigned tick,int leaving,unsigned dialog){
    char reason[32],text[96];
    if(!tick || sscanf(fields,"tick=%*u reason=%31[a-z-]",reason)!=1)return 0;
    snprintf(text,sizeof text,"tick=%u reason=%s",tick,reason);
    if(leaving && strcmp(reason,"leave"))return 0;
    if(strcmp(reason,"window-close") && strcmp(reason,"exit"))return !strcmp(text,fields);
    if(!r->states)return 0;
    r->close_reason=!strcmp(reason,"exit")?"exit":"window-close";
    if(strcmp(fields,text)){
        if(!strcmp(reason,"exit") || dialog==tick)return 0;
        strcat(text," pause=1");
        if(strcmp(fields,text))return 0;
        r->close_in_pause=1;
    }
    r->close_tick=tick;
    return 1;
}
static int tape_scan_header(tape_reader *r,FILE *file){
    r->file=file;
    if(!r->file || fseek(r->file,0,SEEK_END)) return 0;
    long bytes=ftell(r->file);
    if(bytes<=0 || bytes>TAPE_LIMIT)return 0;
    rewind(r->file);
    if(tape_read_row(r)!='H')return 0;
    char hex[137];
    if(sscanf(tape_fields(r),"version=1 exe=%64[0-9a-f] archive=%15[a-zA-Z0-9] sha=%64[0-9a-f] progress=%136[0-9a-f]",
       r->exe,r->archive,r->sha,hex)!=4 || strlen(r->exe)!=64 || strlen(r->sha)!=64 || strlen(hex)!=136)return 0;
    for(int i=0;i<FC_SAVE_BYTES;i++){
        unsigned v;
        if(sscanf(hex+2*i,"%2x",&v)!=1)return 0;
        r->progress[i]=v;
    }
    /* Extensions follow the fixed progress field. Do not silently accept
       partial/duplicate initial state or inject any tape-provided address. */
    const char *progress=strstr(tape_fields(r)," progress=");
    if(!progress || strncmp(progress+10,hex,136))return 0;
    const char *suffix=progress+10+136;
    r->cameras[0]=r->cameras[1]=fc_camera_defaults();
    while(*suffix) {
        if(!r->assisted && !strncmp(suffix," assisted=1",11)){
            r->assisted=1;suffix+=11;
        }else if(!r->custom && !strncmp(suffix," custom=1",9)){
            r->custom=1;suffix+=9;
        }else if(!r->pads && !strncmp(suffix," pads=1",7)){
            r->pads=1;suffix+=7;
        }else if(!r->spawns && !strncmp(suffix," spawns=1",9)){
            r->spawns=1;suffix+=9;
        }else if(!r->debris && !strncmp(suffix," debris=1",9)){
            r->debris=1;suffix+=9;
        }else if(!r->has_cameras && !strncmp(suffix," cameras=",9)){
            if(!tape_decode_cameras(suffix+9,r->cameras))return 0;
            r->has_cameras=1;
            suffix+=9+TAPE_CAMERA_DIGITS;
        }else if(!r->has_carry && !strncmp(suffix," carry=",7)){
            suffix+=7;
            if(strspn(suffix,"0123456789abcdef")!=64)return 0;
            for(unsigned i=0;i<8;i++,suffix+=8) {
                unsigned word;
                if(sscanf(suffix,"%8x",&word)!=1)return 0;
                r->carry[i]=word;
            }
            r->has_carry=1;
        }else return 0;
    }
    if(!fc_profile_progress_supported(r->progress))return 0;
    if(r->custom && (r->progress[FC_SAVE_PLAYERS]!=1 || r->progress[FC_SAVE_PA]!=FC_CUSTOM_SLOT || r->progress[FC_SAVE_MODE] ||
       strcmp(r->archive,fc_pa_files[FC_CUSTOM_SLOT])))return 0;
    return 1;
}
/* Old marks have no text. A modern bookmark may have a note. Always
   check both forms, including rows beyond the browser's display limit. */
static int tape_scan_bookmark(const char *fields,unsigned tick,fc_replay_details *details){
    fc_replay_mark *mark=NULL;
    if(details && details->count<FC_REPLAY_MARK_LIMIT)
        mark=&details->marks[details->count];
    int note=fc_replay_decode_bookmark(fields,tick,mark?mark->text:NULL);
    if(note<0)return 0;
    if(!note){
        if(!tape_is_mark(fields))return 1;
        unsigned when;
        if(sscanf(fields,"tick=%u",&when)!=1 || when!=tick)return 0;
    }
    if(details)++details->total;
    if(mark){
        mark->tick=tick;
        mark->elapsed=details->elapsed;
        ++details->count;
    }
    return 1;
}

static int tape_scan(tape_reader *r,FILE *file,fc_replay_details *details,fc_watch_timeline *timeline){
    if(!tape_scan_header(r,file))return 0;
    int c,last=0,leaving=0;
    unsigned expected=1,seeds=0,last_map_clock=0,dialog=0;
    while((c=tape_read_row(r))>0) {
        const char *fields=tape_fields(r);
        unsigned tick,clock,delta,a,b,other,seed;
        if(last=='Z' || !strchr("STEPDAFZB",c)) return 0;
        /* Leaving the mission is the last player command. Some valid
           exits have no dialog, such as a camera key on the PA results. */
        if(leaving && (c=='T' || c=='D' || c=='A'))return 0;
        if(c=='B'){
            if(expected!=1 || r->batch_count>=sizeof r->batches ||
               strncmp(fields,"blocks=",7) || fields[7]<'1' || fields[7]>'4' || fields[8])return 0;
            r->batches[r->batch_count++]=fields[7]-'0';
        }
        if(c=='T'){
            if(!seeds || sscanf(fields,"tick=%u clock=%u delta=%u a=%u b=%u other=%u",
                &tick,&clock,&delta,&a,&b,&other)!=6 || tick!=expected || delta>60)return 0;
            ++expected;
            if(details)details->elapsed+=delta;
            if(timeline)fc_watch_index_tick(timeline,tick,delta);
        }
        if(c=='S') {
            if(sscanf(fields,"seed=%u",&seed)!=1)return 0;
            seeds++;
        }
        if(c=='P'){
            if(sscanf(fields,"tick=%u",&tick)!=1 || !tick || tick!=expected-1)return 0;
            r->states++;
        }
        if(c=='E' && tape_is_map_clock(fields)){
            if(last_map_clock==expected-1 ||
               !tape_decode_map_clock(fields,expected-1,&clock))return 0;
            last_map_clock=expected-1;
            r->map_clocks++;
        }
        /* Marks describe the previous input, including pauses at tick zero.
           Never let a mark advance the playback clock. */
        if(c=='E' && !tape_scan_bookmark(fields,expected-1,details))return 0;
        if(c=='D' || c=='A' || c=='Z'){
            if(sscanf(fields,"tick=%u",&tick)!=1 || tick!=expected-1)return 0;
            const char *action=strstr(fields," action=");
            if(c=='D' && !tape_decode_dialog(fields,tick,NULL))return 0;
            if(c=='D'){dialog=tick;leaving|=!strcmp(action," action=leave");}
            if(c=='A' && (!action || !fc_dev_recorded_action(action+8)))return 0;
            if(c=='Z' && !tape_decode_end(r,fields,tick,leaving,dialog))return 0;
        }
        last=c;
    }
    if(c || ferror(r->file) || !feof(r->file) || last!='Z' || expected==1)return 0;
    r->samples=expected-1;
    if(details)details->ticks=r->samples;
    return !timeline || fc_watch_index_end(timeline);
}

/* Library scans cannot borrow the playback cursor or change its state.
   The caller retains the file and its original position, even on failure. */
int fc_replay_read_header(FILE *file,fc_replay_entry *entry){
    fpos_t position;
    if(!file || !entry || fgetpos(file,&position))return 0;
    tape_reader scratch={0};
    int valid=tape_scan_header(&scratch,file);
    if(fsetpos(file,&position) || !valid)return 0;
    memcpy(entry->exe,scratch.exe,sizeof entry->exe);
    memcpy(entry->archive,scratch.archive,sizeof entry->archive);
    memcpy(entry->sha,scratch.sha,sizeof entry->sha);
    entry->mode=scratch.progress[FC_SAVE_MODE];
    entry->slot=scratch.progress[entry->mode?FC_SAVE_CW:FC_SAVE_PA];
    entry->level=entry->mode?0:scratch.progress[FC_SAVE_SELECTED+entry->slot]+1;
    entry->players=scratch.progress[FC_SAVE_PLAYERS];
    entry->custom=scratch.custom;
    entry->assisted=scratch.assisted;
    entry->has_carry=scratch.has_carry;
    return 1;
}
static int tape_validate(FILE *file,fc_replay_details *details){
    fpos_t position;
    if(!file || fgetpos(file,&position))return 0;
    tape_reader scratch={0};
    int valid=tape_scan(&scratch,file,details,NULL);
    return !fsetpos(file,&position) && valid;
}
int fc_replay_validate(FILE *file){
    return tape_validate(file,NULL);
}
int fc_replay_inspect(FILE *pin,const fc_replay_entry *entry,fc_replay_details *details){
    if(!details)return 0;
    memset(details,0,sizeof *details);
    if(!entry || entry->status!=FC_REPLAY_READY || !entry->size)return 0;
    if(tape_validate(pin,details) && details->ticks==entry->ticks)return 1;
    /* A bad footer must not leave the caller with usable partial results. */
    memset(details,0,sizeof *details);
    return 0;
}

#ifndef FC_TAPE_VALIDATE_ONLY
static tape_reader reader;
/* The next command can be read after tape_tick has already advanced.
   Pair each observation with the last input actually published. A
   tactical map can consume several inputs without a world update. */
static struct {
    unsigned tick;
    char position[320],rng[48];
} tape_live;
static void tape_compare_state(unsigned tick,const char *saved){
    if(!tape_live.tick || tape_live.tick!=tick)return;
    tape_live.tick=0;
    /* V1's actor digest can include recycled storage. Camera and frame
       pixels can also differ on purpose. Neither steers this comparison.
       Older, shorter observation layouts provide no reliable verdict. */
    const char *actors=strstr(saved," actors="),*rng=strstr(saved," rng1=");
    if(!actors || !rng || !strstr(saved," owners=") || !strstr(rng," rng2="))return;
    size_t n=(size_t)(actors-saved);
    if(n!=strlen(tape_live.position) || memcmp(saved,tape_live.position,n) ||
       strncmp(rng,tape_live.rng,strlen(tape_live.rng)))fc_watch_drift(tick);
}
/* Takes ownership of the stream, including when a malformed file is rejected. */
static int tape_read_stream(FILE *file,fc_watch_timeline *timeline){
    if(!file)return 0;
    if(tape_scan(&reader,file,NULL,timeline) && !fseek(file,0,SEEK_SET)){
        reader.rows=0;
        if(tape_read_row(&reader)=='H'){
            fprintf(stderr,"replay source=%s archive=%s samples=%u\n",reader.exe,reader.archive,reader.samples);
            return 1;
        }
    }
    fclose(file);
    memset(&reader,0,sizeof reader);
    return 0;
}
static int tape_read_header(const char *file){
    return tape_read_stream(fopen(file,"rb"),NULL);
}
static const char *tape_next(char wanted){
    int c;
    for(;;){
        c=tape_read_row(&reader);
        const char *fields=c>0?tape_fields(&reader):NULL;
        /* Looking ahead for T already advanced tape_tick. Keep the mark on
           the input that was published when the player requested it. */
        if(c=='E'){
            if(tape_is_mark(fields))tape_row('E',"tick=%u kind=mark",reader.tick);
            int bookmark=fc_replay_decode_bookmark(fields,reader.tick,NULL);
            if(bookmark<0)fc_player_fatal("invalid replay bookmark at %u",reader.tick);
            if(bookmark)tape_row('E',"%s",fields);
        }
        if(c=='E' && tape_is_map_clock(fields)){
            if(wanted!='R')fc_player_fatal("unexpected replay map clock at %u",reader.tick);
            return fields;
        }
        if(c=='P')tape_compare_state(reader.tick,fields);
        if(c=='P' || c=='E' || c=='F' || c=='B')continue;
        if(c=='A' && (wanted=='D' || (wanted=='Z' && reader.close_in_pause))){
            unsigned tick,action;
            if(sscanf(fields,"tick=%u action=%u",&tick,&action)!=2 || tick!=reader.tick ||
               !fc_assist_command(action))fc_player_fatal("replay assist failed at %u",reader.tick);
            continue;
        }
        break;
    }
    if(c!=wanted) fc_player_fatal("replay order mismatch at %u expected %c got %d",reader.rows,wanted,c);
    if(c=='D' && !tape_decode_dialog(tape_fields(&reader),reader.tick,reader.cameras))
        fc_player_fatal("invalid replay dialog at %u",reader.tick);
    return tape_fields(&reader);
}
static const char *tape_expect_end(unsigned tick,const char *reason,int pause){
    char text[96];
    snprintf(text,sizeof text,"tick=%u reason=%s%s",tick,reason,pause?" pause=1":"");
    const char *end=tape_next('Z');
    if(strcmp(end,text) || fgetc(reader.file)!=EOF || !feof(reader.file) || ferror(reader.file))
        fc_player_fatal("replay end mismatch at %u expected %s got %s",reader.rows,text,end);
    return end;
}
#endif
