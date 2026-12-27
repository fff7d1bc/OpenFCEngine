/* Playback owns a fresh simulation. No save/load round trip, no borrowed
   player pointers, no additional recording. One unnamed mapping carries
   the selected catalog entry to our own child and new observations back. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include "input/desktop_events.h"
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <stdatomic.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <crt_externs.h>
#endif
#endif
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include "platform/game_window.h"
#include <SDL3/SDL.h>
#include "platform/desktop_paths.h"
#include "platform/fc_screen.h"
#include "platform/player_exit.h"
#include "replay_session.h"
#include "replay_bookmarks.h"
#include "replay_frames.h"
#include "replay_viewer.h"
#include "gameplay/missions/progress_layout.h"
#include "gameplay/missions/mission_slots.h"
#include "maps/custom.h"
#include "ui/frontend.h"
#include "platform/window_mode.h"
#include "rendering/opengl/appearance.h"
#include "rendering/scene.h"
#include "input/pad.h"

int fc_file_identity(const char *,char [65]);

/* Shared memory only. FVW3 widens the note arrays in both directions. */
enum { SIGNATURE=0x46565733 };
enum { WATCH_INSPECT=1, WATCH_COMPARE=2 };
_Static_assert(FC_WATCH_HISTORY>FC_REPLAY_RECENT_UNITS+FC_WATCH_BACK_UNITS,
               "Keep time for a full rewind from the oldest retained picture");
typedef struct {
    unsigned signature;
#ifdef _WIN32
    DWORD owner_id;
    volatile LONG cancel, result;
#else
    pid_t owner_id;
    _Atomic int cancel, result;
#endif
    fc_replay_entry entry;
    unsigned selected,prior,rate;
    /* A clean stop may ask the owner for a specific picture. The next
       child consumes the destination and inspection flags just once. */
    unsigned back,from,inspect;
    uint64_t back_time;
    fc_replay_details details;
    fc_watch_edits edits;
} watch_session;

static watch_session *viewer;
static int stopping,finished,inspecting,rewinding,comparing;
static unsigned target,selected_mark,last_tick,armed_tick;
static uint64_t elapsed,target_time;
static fc_watch_history history;
static fc_watch_timeline timeline;
static fc_replay_frames *recent;
static unsigned generation;
static int cache_enabled,cache_hd;

/* Values are milliseconds per 300 recorded clock units. Only presentation
   waits change. The input, clock and delta reaching the game stay intact. */
enum { NORMAL_RATE=2 };
static const struct { const char *label; unsigned ms; } rates[]={
    {"0.25X",4000},{"0.5X",2000},{"NORMAL",1000},{"2X",500},{"4X",250}
};
static unsigned rate=NORMAL_RATE;

int fc_watching(void){return viewer!=NULL;}
fc_watch_timeline *fc_watch_index(void){return &timeline;}
uint32_t fc_watch_custom_bytes(void){return viewer? viewer->details.custom_bytes : 0;}
int fc_watch_stopping(void){return stopping || (viewer && fc_window_close_requested());}

static int cancel_child(watch_session *s){
#ifdef _WIN32
    return InterlockedExchange(&s->cancel,1);
#else
    return atomic_exchange(&s->cancel,1);
#endif
}
static void poll_owner(watch_session *s){
    SDL_Event e;
    while(SDL_PollEvent(&e)){
        if(!fc_game_event(&e))continue;
        if(e.type==SDL_EVENT_QUIT || e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED){
            if(!cancel_child(s))fc_post_close();
        }
    }
    if(fc_window_close_requested())cancel_child(s);
}
static int child_result(const watch_session *s,int failed,fc_watch_edits *edits){
    int status=s->result;
    if(failed && status!=FC_WATCH_MISSING && status!=FC_WATCH_INCOMPATIBLE)status=FC_WATCH_FAILED;
    if(s->edits.count>FC_REPLAY_MARK_LIMIT-edits->count)return FC_WATCH_FAILED;
    memcpy(edits->marks+edits->count,s->edits.marks,s->edits.count*sizeof *edits->marks);
    edits->count+=s->edits.count;
    if(s->edits.drift && (!edits->drift || s->edits.drift<edits->drift))edits->drift=s->edits.drift;
    return status;
}

#ifdef _WIN32
typedef HANDLE watch_channel;
static HANDLE owner;

static watch_session *create_session(watch_channel *out){
    SECURITY_ATTRIBUTES security={sizeof security,NULL,TRUE};
    HANDLE channel=CreateFileMappingW(INVALID_HANDLE_VALUE,&security,PAGE_READWRITE,0,sizeof(watch_session),NULL);
    if(!channel)return NULL;
    watch_session *s=MapViewOfFile(channel,FILE_MAP_WRITE,0,0,sizeof *s);
    if(!s){CloseHandle(channel);return NULL;}
    s->owner_id=GetCurrentProcessId();
    *out=channel;
    return s;
}
static void unmap_session(watch_session *s){UnmapViewOfFile(s);}
static void close_channel(watch_channel channel){CloseHandle(channel);}
static int owner_closed(void){return viewer->cancel || WaitForSingleObject(owner,0)!=WAIT_TIMEOUT;}

/* Pass only this mapping. Neither a custom mission nor a recording ever
   contributes characters to a command line or supplies an executable. */
static int start_child(HANDLE channel,PROCESS_INFORMATION *process){
    wchar_t image[4096],cmd[4200];
    DWORD length=GetModuleFileNameW(NULL,image,_countof(image));
    if(!length || length>=_countof(image))return 0;
    int n=swprintf(cmd,_countof(cmd),L"\"%ls\" --watch %llx",image,(unsigned long long)(uintptr_t)channel);
    if(n<=0 || (size_t)n>=_countof(cmd))return 0;
    STARTUPINFOEXW si={0};
    si.StartupInfo.cb=sizeof si;
    SIZE_T size=0;
    InitializeProcThreadAttributeList(NULL,1,0,&size);
    if(!size || !(si.lpAttributeList=malloc(size)))return 0;
    int started=0;
    if(InitializeProcThreadAttributeList(si.lpAttributeList,1,0,&size)){
        if(UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                     &channel,sizeof channel,NULL,NULL))
            started=CreateProcessW(image,cmd,NULL,NULL,TRUE,EXTENDED_STARTUPINFO_PRESENT,
                                   NULL,NULL,&si.StartupInfo,process);
        DeleteProcThreadAttributeList(si.lpAttributeList);
    }
    free(si.lpAttributeList);
    return started;
}
static int run_child(watch_channel channel,watch_session *s,unsigned seek,fc_watch_edits *edits){
    PROCESS_INFORMATION process={0};
    if(!start_child(channel,&process)){
        fprintf(stderr,"viewer launch failed error=%lu\n",(unsigned long)GetLastError());
        return FC_WATCH_FAILED;
    }
    CloseHandle(process.hThread);
    fprintf(stderr,"viewer started pid=%lu archive=%s target=%u\n",
            (unsigned long)process.dwProcessId,s->entry.archive,seek);
    while(WaitForSingleObject(process.hProcess,20)==WAIT_TIMEOUT)poll_owner(s);
    DWORD code=0;
    int status=FC_WATCH_FAILED;
    if(GetExitCodeProcess(process.hProcess,&code) && code!=STILL_ACTIVE)
        status=child_result(s,code!=0,edits);
    fprintf(stderr,"viewer returned exit=%lu result=%d marks=%u\n",
            (unsigned long)code,status,edits->count);
    CloseHandle(process.hProcess);
    return status;
}
static watch_session *receive_session(const char *token){
    if(!token || !*token || strlen(token)>16 || strspn(token,"0123456789abcdef")!=strlen(token))return NULL;
    HANDLE channel=(HANDLE)(uintptr_t)strtoull(token,NULL,16);
    watch_session *s=MapViewOfFile(channel,FILE_MAP_WRITE,0,0,sizeof *s);
    if(!s)return NULL;
    CloseHandle(channel);
    if(s->owner_id==GetCurrentProcessId()){unmap_session(s);return NULL;}
    return s;
}
#else
typedef int watch_channel;

/* The child receives an unlinked shared file as descriptor 3. Keep the
   original descriptor above 3 so dup2 also clears close-on-exec. */
static watch_session *create_session(watch_channel *out){
    FILE *tmp=tmpfile();
    if(!tmp)return NULL;
    int channel=fcntl(fileno(tmp),F_DUPFD_CLOEXEC,4);
    fclose(tmp);
    if(channel<0)return NULL;
    watch_session *s=MAP_FAILED;
    if(!ftruncate(channel,sizeof *s))
        s=mmap(NULL,sizeof *s,PROT_READ|PROT_WRITE,MAP_SHARED,channel,0);
    if(s==MAP_FAILED){close(channel);return NULL;}
    s->owner_id=getpid();
    *out=channel;
    return s;
}
static void unmap_session(watch_session *s){munmap(s,sizeof *s);}
static void close_channel(watch_channel channel){close(channel);}
static int owner_closed(void){return viewer->cancel || getppid()!=viewer->owner_id;}

static int start_child(int channel,pid_t *pid){
    char image[PATH_MAX];
    if(!fc_executable_path(image,sizeof image))return 0;
    char *args[]={image,"--watch","3",NULL};
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attr;
    if(posix_spawn_file_actions_init(&actions))return 0;
    int ok=0;
    if(!posix_spawnattr_init(&attr)){
#ifdef __APPLE__
        ok=!posix_spawnattr_setflags(&attr,POSIX_SPAWN_CLOEXEC_DEFAULT) &&
           !posix_spawn_file_actions_addinherit_np(&actions,STDOUT_FILENO) &&
           !posix_spawn_file_actions_addinherit_np(&actions,STDERR_FILENO) &&
           !posix_spawn_file_actions_adddup2(&actions,channel,3) &&
           !posix_spawn(pid,image,&actions,&attr,args,*_NSGetEnviron());
#else
        ok=!posix_spawn_file_actions_adddup2(&actions,channel,3) &&
           !posix_spawn_file_actions_addclosefrom_np(&actions,4) &&
           !posix_spawn(pid,image,&actions,&attr,args,environ);
#endif
        posix_spawnattr_destroy(&attr);
    }
    posix_spawn_file_actions_destroy(&actions);
    return ok;
}
static int wait_for_child(watch_session *s,pid_t child){
    int status;
    for(;;){
        pid_t n=waitpid(child,&status,WNOHANG);
        if(n==child)return WIFEXITED(status)?WEXITSTATUS(status):-1;
        if(n<0 && errno!=EINTR)return -1;
        poll_owner(s);
        SDL_Delay(20);
    }
}
static int run_child(watch_channel channel,watch_session *s,unsigned seek,fc_watch_edits *edits){
    (void)seek;
    pid_t child;
    if(!start_child(channel,&child))return FC_WATCH_FAILED;
    int code=wait_for_child(s,child);
    int status=child_result(s,code!=0,edits);
    fprintf(stderr,"viewer returned exit=%d result=%d marks=%u\n",code,status,edits->count);
    return status;
}
static watch_session *receive_session(const char *token){
    if(!token || strcmp(token,"3"))return NULL;
    struct stat st;
    if(fstat(3,&st) || !S_ISREG(st.st_mode) || st.st_nlink!=0 ||
       st.st_size!=sizeof(watch_session) || st.st_uid!=getuid())return NULL;
    watch_session *s=mmap(NULL,sizeof *s,PROT_READ|PROT_WRITE,MAP_SHARED,3,0);
    close(3);
    if(s==MAP_FAILED)return NULL;
    if(s->owner_id!=getppid()){unmap_session(s);return NULL;}
    return s;
}
#endif

/* A late pause can arrive after the current picture was drawn in 4:3.
   Only an explicit comparison may restart at that very same input. */
static int valid_destination(const watch_session *s,unsigned ticks){
    if(s->rate>=SDL_arraysize(rates) || (s->inspect&~(WATCH_INSPECT|WATCH_COMPARE)))return 0;
    if(!s->back)return !s->inspect;
    return s->from<=ticks &&
           (s->back<s->from || (s->back==s->from && (s->inspect&WATCH_COMPARE)));
}

int fc_watch_launch(const fc_replay_entry *entry,const fc_replay_details *details,
                    unsigned selected,fc_watch_edits *edits){
    edits->count=edits->drift=0;
    if(fc_archive_requires_previous(entry->archive))return FC_WATCH_INCOMPATIBLE;
    SDL_Window *window=fc_game_window();
    if(!window || viewer || selected>details->count || details->count>FC_REPLAY_MARK_LIMIT)
        return FC_WATCH_FAILED;
    unsigned seek=fc_watch_mark_tick(details,selected);
    if(seek>details->ticks)return FC_WATCH_FAILED;
    watch_channel channel;
    watch_session *s=create_session(&channel);
    if(!s)return FC_WATCH_FAILED;
    s->signature=SIGNATURE;
    s->selected=selected;
    s->rate=NORMAL_RATE;

    int mixer=fc_watch_hold_audio(1);
    fc_pad_pump(FC_PAD_OFF);
    SDL_HideWindow(window);
    int status;
    for(;;){
        /* Each pass has a fresh simulation and an empty output list.
           The browser still holds the original read pin. A failed
           restart cannot overwrite earlier notes or trigger a retry. */
        s->entry=*entry;
        s->details=*details;
        if(!fc_watch_pending(&s->details,edits->marks,edits->count)){status=FC_WATCH_FAILED;break;}
        s->prior=edits->count;
        s->edits=(fc_watch_edits){.drift=edits->drift};
        s->result=FC_WATCH_FAILED;
        status=run_child(channel,s,seek,edits);
        if(status!=FC_WATCH_STOPPED || !s->back)break;
        poll_owner(s);
        if(s->cancel || fc_window_close_requested())break;
        if(!valid_destination(s,details->ticks)){status=FC_WATCH_FAILED;break;}
        seek=s->back;
    }
    SDL_ShowWindow(window);
    SDL_RaiseWindow(window);
    if(mixer)fc_watch_hold_audio(0);
    fc_pad_pump(FC_PAD_OFF);
    unmap_session(s);
    close_channel(channel);
    return status;
}
static void take_destination(watch_session *s){
    selected_mark=s->selected;
    rewinding=!!s->back;
    target=rewinding?s->back:fc_watch_mark_tick(&s->details,selected_mark);
    target_time=rewinding?s->back_time:selected_mark?s->details.marks[selected_mark-1].elapsed:0;
    rate=s->rate;
    inspecting=!!(s->inspect&WATCH_INSPECT);
    comparing=!!(s->inspect&WATCH_COMPARE);
    s->inspect=s->back=0;
}
FILE *fc_watch_open(const char *token){
    watch_session *s=receive_session(token);
    if(!s)return NULL;
    if(s->signature!=SIGNATURE || s->edits.count || s->prior>s->details.count ||
       !valid_destination(s,s->details.ticks) ||
       s->details.count>FC_REPLAY_MARK_LIMIT || s->details.count>s->details.total ||
       s->selected>s->details.count || fc_watch_mark_tick(&s->details,s->selected)>s->details.ticks ||
       (s->back && s->selected && fc_watch_mark_tick(&s->details,s->selected)!=s->back) ||
       s->entry.file[SDL_arraysize(s->entry.file)-1] || !s->entry.file[0] ||
       s->entry.archive[sizeof s->entry.archive-1] || s->entry.sha[sizeof s->entry.sha-1]){
        unmap_session(s);
        return NULL;
    }
#ifdef _WIN32
    owner=OpenProcess(SYNCHRONIZE,FALSE,s->owner_id);
    if(!owner){unmap_session(s);return NULL;}
#endif
    FILE *f=fc_replay_open(&s->entry);
    if(!f){
#ifdef _WIN32
        CloseHandle(owner);
#endif
        unmap_session(s);
        return NULL;
    }
    viewer=s;
    timeline=(fc_watch_timeline){.duration=s->details.elapsed,.ticks=s->details.ticks};
    const char *cache=SDL_getenv("OPENFC_REPLAY_CACHE");
    cache_enabled=!cache || strcmp(cache,"0");
    take_destination(s);
    fc_watch_silence(target!=0);
    fprintf(stderr,"viewer visit archive=%s target=%u\n",s->entry.archive,target);
    return f;
}
int fc_watch_validate(const char *archive,const char *sha,int tagged,const uint8_t *progress){
    if(!viewer)return 0;
    const fc_replay_entry *e=&viewer->entry;
    int campaign=progress[FC_SAVE_MODE];
    unsigned slot=progress[campaign?FC_SAVE_CW:FC_SAVE_PA];
    const char *selected=fc_slot_file(campaign,slot);
    viewer->result=FC_WATCH_INCOMPATIBLE;
    if(!selected || strcmp(archive,selected) || strcmp(sha,e->sha) || strcmp(archive,e->archive) ||
       (unsigned)tagged!=e->custom || e->mode!=(unsigned)campaign || slot!=e->slot ||
       e->players!=progress[FC_SAVE_PLAYERS])return 0;
    viewer->result=FC_WATCH_MISSING;
    if(strcmp(archive,fc_pa_files[FC_CUSTOM_SLOT])){
        char file[64],actual[65];
        snprintf(file,sizeof file,"missions/%s",archive);
        if(fc_mission_problem(archive) || !fc_file_identity(file,actual) || strcmp(actual,sha))return 0;
    }
    /* The existing Custom resolver handles Mp and old in-place maps.
       Leave this result until the resolver succeeds and polling begins. */
    return 1;
}

/* The live input path only requests controls. Never modify a recorded
   keystroke or enter the game's own pause or controller mappings. */
static int pause_requested,mark_requested,cancel_loading,started;
static uint64_t deadline;
/* Make one presentation decision for both cameras at each input.
   The first preview always shows a complete picture. */
enum { PREVIEW_MS=125 };
static uint64_t next_preview;
static int omitted;
static int outside_cache(unsigned tick){
    return target>tick && target_time>elapsed && target_time-elapsed>FC_REPLAY_RECENT_UNITS;
}
/* Classic can keep its completed RGB565 picture for stepping even if we
   skip a window swap. HD needs both cameras drawn to retain a picture. */
static int preview_only(unsigned tick){
    return target>tick && (!fc_scene_active() || outside_cache(tick));
}
static int viewer_input(const SDL_Event *event){
    switch(event->type){
    case SDL_EVENT_KEY_DOWN:
        if(!event->key.repeat && !(event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT))){
            SDL_Scancode key=event->key.scancode;
            /* A jump before the picture cache starts a fresh viewer.
               Escape still means pause while that jump is loading. */
            if(!last_tick && !rewinding && key==SDL_SCANCODE_ESCAPE)cancel_loading=1;
            if(key==SDL_SCANCODE_ESCAPE || key==SDL_SCANCODE_SPACE || key==SDL_SCANCODE_PAUSE)
                pause_requested=1;
            if(key==SDL_SCANCODE_F8)mark_requested=pause_requested=1;
        }
        return 1;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if(fc_pad_enabled() && SDL_GetKeyboardFocus()==fc_game_window() &&
           event->gbutton.button==SDL_GAMEPAD_BUTTON_START){
            if(!last_tick && !rewinding)cancel_loading=1;
            pause_requested=1;
        }
        return 1;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if(event->button.button==SDL_BUTTON_LEFT || event->button.button==SDL_BUTTON_RIGHT)
            pause_requested=1;
        return 1;
    case SDL_EVENT_MOUSE_BUTTON_UP: case SDL_EVENT_MOUSE_MOTION: case SDL_EVENT_MOUSE_WHEEL: case SDL_EVENT_KEY_UP:
        return 1;
    default:
        return 0;
    }
}
static void discard_recent(void){
    fc_replay_frames_destroy(recent);
    recent=NULL;
}
/* Keep the last few seconds in the viewer only. A 4K readback for
   every tick would stall the GPU and use several gigabytes. Borrow the
   decoder's finished cameras now and only draw a copy when requested. */
static void remember_picture(unsigned tick,const uint8_t *pixels){
    if(!cache_enabled)return;
    int hd=fc_scene_active();
    unsigned epoch=0;
    fc_replay_picture p={.tick=tick,.previous=history.previous,.elapsed=elapsed};
    if(hd)p.main=fc_scene_cameras(tick,&p.left,&epoch);
    else p.classic=pixels;
    /* A gap would silently skip pictures during review. Keep only a
       contiguous run from one set of texture revisions. */
    if(!p.main && !p.classic){
        discard_recent();
        return;
    }
    if(hd!=cache_hd || epoch!=generation)discard_recent();
    cache_hd=hd;
    generation=epoch;
    if(!recent)recent=fc_replay_frames_create(128u*1024*1024);
    if(!fc_replay_frames_push(recent,&p)){
        discard_recent();
        cache_enabled=0;
        fprintf(stderr,"viewer recent pictures unavailable tick=%u\n",tick);
    }
}
static int show_recent(const fc_replay_picture *p){
    if(!p)return 0;
    SDL_Surface *frame=p->classic?fc_panel_classic_frame(p->classic):fc_scene_redraw(p->main,p->left);
    if(!frame)return 0;
    int shown=fc_panel_pause_image(frame,p->main!=NULL);
    SDL_DestroySurface(frame);
    return shown;
}
static void leave_viewer(int result){
    discard_recent();
    stopping=1;
    viewer->result=result;
    fprintf(stderr,"viewer leaving result=%d marks=%u\n",result,viewer->edits.count);
    fc_exit_player(0);
}
static int owner_check(void *unused){
    (void)unused;
    return owner_closed()?-1:0;
}
static int add_mark(fc_watch_point point,int note){
    fc_watch_edits *edits=&viewer->edits;
    if(viewer->details.total>=FC_REPLAY_MARK_LIMIT)return 0;
    fc_replay_mark *mark=&edits->marks[edits->count];
    *mark=(fc_replay_mark){.tick=point.tick,.elapsed=point.elapsed};
    if(note && !fc_panel_note(mark->text,sizeof mark->text,owner_check))return 0;
    /* A review can now reach a note again before leaving this process.
       Keep the working menu sorted and the owner's output list separate. */
    if(!fc_watch_pending(&viewer->details,mark,1))return 0;
    ++edits->count;
    fprintf(stderr,"viewer bookmark tick=%u text=%d\n",point.tick,note);
    return 1;
}
void fc_watch_drift(unsigned tick){
    if(!viewer || !tick || (viewer->edits.drift && viewer->edits.drift<=tick))return;
    viewer->edits.drift=tick;
    fprintf(stderr,"viewer state differs tick=%u\n",tick);
}
static unsigned choose_rate(int action){
    unsigned n=SDL_arraysize(rates);
    if(action>=FC_REVERSE)return (rate+(action/FC_REVERSE==1?n-1:1))%n;
    fc_panel menu={"PLAYBACK SPEED","SOUND PLAYS AT NORMAL SPEED ONLY.",
                   SDL_arraysize(rates)+1,(int)rate,{0},0};
    for(unsigned i=0;i<SDL_arraysize(rates);i++)menu.labels[i]=rates[i].label;
    menu.labels[menu.rows-1]="CANCEL";
    fc_panel_values values={.page=FC_SETTINGS_PICKER,.selected=(int)rate};
    int choice=fc_panel_settings(&menu,&values,owner_check,NULL);
    return (unsigned)choice<n?(unsigned)choice:rate;
}

static uint64_t review_time(unsigned position){
    return timeline.point[position].elapsed;
}
static int review_position(const fc_replay_details *d,uint64_t time,unsigned tick){
    return d->elapsed?(int)(time*FC_WATCH_TRACK/d->elapsed):
           d->ticks?(int)((uint64_t)tick*FC_WATCH_TRACK/d->ticks):0;
}

/* The simulation stays at head while the cursor is on a recent picture.
   Use the cursor's clock for the menu, stepping and every new bookmark. */
static int review_menu(fc_watch_point point,unsigned head,int focus,const char *status,
                       fc_pause_bookmarks marks,unsigned back,unsigned *position){
    const fc_replay_details *d=&viewer->details;
    char body[80],warning[64],resume[80],clock[40],next[48]="";
    snprintf(warning,sizeof warning,"PLAYBACK DIFFERS FROM TICK %u.",viewer->edits.drift);
    int browsing=point.tick!=head,full=d->total>=FC_REPLAY_MARK_LIMIT;
    int picture=browsing || point.tick==history.latest;
    unsigned sec=(unsigned)(point.elapsed/300),total=(unsigned)(d->elapsed/300);
    snprintf(clock,sizeof clock,"%02u:%02u.%02u / %02u:%02u",
        sec/60,sec%60,(unsigned)(point.elapsed%300/3),total/60,total%60);
    if(marks.note)snprintf(body,sizeof body,"%s     TICK %u",clock,point.tick);
    else snprintf(body,sizeof body,"TICK %u     %u BOOKMARK%s",point.tick,d->total,d->total==1?"":"S");
    if(marks.next_row){
        unsigned t=(unsigned)(d->marks[marks.next_row-1].elapsed/300);
        snprintf(next,sizeof next,"NEXT BOOKMARK AT %02u:%02u",t/60,t%60);
    }
    int positions[FC_REPLAY_MARK_LIMIT];
    for(unsigned i=0;i<d->count;i++)
        positions[i]=review_position(d,d->marks[i].elapsed,d->marks[i].tick);
    snprintf(resume,sizeof resume,"REVIEW PLAYS SILENTLY TO %02u:%02u.%02u.",
        (unsigned)(elapsed/18000),(unsigned)(elapsed/300%60),(unsigned)(elapsed%300/3));
    int edited=viewer->edits.count || viewer->prior;
    fc_replay_track track={.time_at=review_time,.position=-1};
    const char *hints[REVIEW_CHOICES]={
        [REVIEW_RESUME]=browsing?resume:!picture?"NO NEW PICTURE AT THIS INPUT.":
                        fc_pad_connected()?"LEFT / RIGHT   CHOOSE A TIME TO JUMP TO.":
                        "CLICK THE TIMELINE OR USE LEFT / RIGHT TO JUMP.",
        [REVIEW_MARK]="MARK THIS MOMENT. F8 DURING PLAY ALSO MARKS IT.",
        [REVIEW_NOTE]="TYPE A NOTE FOR THIS MOMENT.",
        [REVIEW_FRAME]="LEFT -5S   SHIFT+LEFT -1   RIGHT +1   N NOTE   C COMPARE",
        [REVIEW_SPEED]="CHOOSE A SPEED OR STEP WITH LEFT / RIGHT.",
        [REVIEW_BACK]=back && !fc_replay_frames_find(recent,back)?
            "REWIND PLAYS FROM THE START AND CAN TAKE TIME.":"PAUSE ON AN EARLIER FRAME.",
        [REVIEW_COMPARE]=!fc_scene_active() && !fc_scene_can_switch()?"AN HD RENDERER IS REQUIRED.":
            browsing || (point.tick!=armed_tick && !fc_scene_compare_ready(point.tick))?
            "THE REPLAY WILL RESTART AND SEEK TO THIS FRAME.":
            "COMPARE APPEARANCE AND SAVE CLEAN SCREENSHOTS.",
        [REVIEW_NEXT]="PAUSE AT THE NEXT BOOKMARK.",
        [REVIEW_STOP]=edited?"RETURN TO REPLAYS AND SAVE A COPY.":"RETURN TO REPLAYS."
    };
    fc_replay_view view={.screen=FC_REVIEW,
        .status=*status?status:full?"BOOKMARK LIMIT REACHED.":marks.note?status:next,
        .moment={.note=marks.note,.clock=clock,.marks=positions,.count=d->count,.track=&track,
            .warning=viewer->edits.drift?warning:rate!=NORMAL_RATE?"SOUND OFF UNTIL NORMAL SPEED.":
                     edited?"NEW MARKS SAVE TO ONE COPY ON RETURN.":NULL,
            .progress=review_position(d,point.elapsed,point.tick)}};
    fc_panel menu={"REPLAY PAUSED",body,REVIEW_CHOICES,focus,
        {"RESUME","ADD BOOKMARK","ADD NOTE","VIEW FRAME","SPEED","BACK 5 SECONDS","COMPARE","NEXT BOOKMARK","STOP REPLAY"},
        (full?(1u<<REVIEW_MARK)|(1u<<REVIEW_NOTE):0)|(picture?0:(1u<<REVIEW_FRAME)|(1u<<REVIEW_COMPARE))|
        (back?0:1u<<REVIEW_BACK)|(marks.next_row?0:1u<<REVIEW_NEXT)};
    fc_panel_values values={.page=FC_SETTINGS_REPLAY,.replay=&view,.hints=hints,
                            .row={[REVIEW_SPEED]=rates[rate].label}};
    int action=fc_panel_settings(&menu,&values,owner_check,NULL);
    if(action==REVIEW_SEEK)*position=(unsigned)track.position;
    return action;
}

static void request_rewind(unsigned head,fc_watch_point destination,unsigned mark,unsigned flags){
    viewer->rate=rate;
    viewer->inspect=flags;
    viewer->from=head;
    viewer->back=destination.tick;
    viewer->back_time=destination.elapsed;
    viewer->selected=mark;
    fprintf(stderr,"viewer rewind from=%u target=%u inspect=%u speed=%s\n",
            head,destination.tick,viewer->inspect,rates[rate].label);
}
static void pause_viewer(unsigned head,int reached){
    fprintf(stderr,"viewer paused tick=%u target=%d\n",head,reached);
    next_preview=0;
    fc_watch_point at={.tick=head,.elapsed=elapsed};
    const fc_replay_details *d=&viewer->details;
    int mixer=fc_watch_hold_audio(1),quit=0;
    /* A bookmark can fall between pictures. There is no image to play
       forward to in that case, so use a fresh seek when leaving it. */
    if(head!=history.latest)discard_recent();
    fc_panel_pause_begin();
    int frame=inspecting && reached;
    int compare=comparing && reached;
    unsigned selected=reached?selected_mark:0;
    const char *status=reached && head>target && !selected?"NEXT AVAILABLE FRAME.":
                       rewinding && reached?"REWOUND.":
                       selected?"BOOKMARK REACHED.":"";
    if(compare && (head!=target || at.elapsed!=target_time || head!=history.latest)){
        status="NO MATCHING PICTURE AT THE REQUESTED TICK.";
        frame=compare=0;
    }
    if(mark_requested && add_mark(at,0))status="BOOKMARK ADDED.";
    mark_requested=pause_requested=rewinding=inspecting=comparing=0;
    selected_mark=target=0;
    target_time=0;
    int focus=REVIEW_RESUME;
    uint64_t playing=0;
    while(!fc_window_close_requested() && !owner_closed()){
        fc_watch_point back=fc_watch_back(&history,at.tick,at.elapsed);
        unsigned want=0,mark=0;
        uint64_t when=at.elapsed;
        int choice=REVIEW_FRAME;
        if(compare){
            choice=REVIEW_COMPARE;
            compare=0;
        }else if(!frame && !playing){
            fc_pause_bookmarks marks=fc_watch_bookmarks_at(d,at.tick,selected);
            unsigned position=0;
            int action=review_menu(at,head,focus,status,marks,back.tick,&position);
            if(fc_window_close_requested() || owner_closed())break;
            choice=action<0?REVIEW_RESUME:action%FC_REVERSE;
            if(choice==REVIEW_SPEED){
                focus=REVIEW_SPEED;
                unsigned picked=choose_rate(action);
                if(picked==rate)continue;
                rate=picked;
                fprintf(stderr,"viewer speed=%s tick=%u\n",rates[rate].label,at.tick);
                continue;
            }
            if(action>=FC_REVERSE){focus=choice;continue;}
            focus=REVIEW_RESUME;
            if(choice==REVIEW_STOP){quit=1;break;}
            if(choice==REVIEW_RESUME){
                if(at.tick==head)break;
                playing=SDL_GetTicks()*300;
                fprintf(stderr,"viewer review play from=%u to=%u speed=%s\n",at.tick,head,rates[rate].label);
                continue;
            }
            if(choice==REVIEW_NEXT){
                mark=marks.next_row;
                if(!mark)continue;
                want=fc_watch_mark_tick(d,mark);
                when=d->marks[mark-1].elapsed;
            }
            if(choice==REVIEW_SEEK){
                if(position>FC_WATCH_TRACK)continue;
                fc_watch_point destination=timeline.point[position];
                want=destination.tick;
                when=destination.elapsed;
                fprintf(stderr,"viewer seek from=%u target=%u position=%u speed=%s\n",
                        at.tick,want,position,rates[rate].label);
                if(want==at.tick){status="ALREADY HERE.";continue;}
            }
        }
        if(choice==REVIEW_FRAME){
            /* The held simulation owns the mixer. Replay the cached
               pictures at the chosen rate until they meet that clock. */
            const fc_replay_picture *next=fc_replay_frames_next(recent,at.tick);
            if(playing){
                if(!next)break;
                playing+=(next->elapsed-at.elapsed)*rates[rate].ms;
            }
            int step=fc_panel_inspect_frame(owner_check,playing?(playing+299)/300:0);
            if(fc_window_close_requested() || owner_closed())break;
            if(step!=FC_INSPECT_NEXT)playing=0;
            frame=0;
            if(step==FC_INSPECT_NEXT || step==FC_INSPECT_STEP){
                frame=step==FC_INSPECT_STEP;
                if(at.tick==head){
                    if(head<d->ticks){target=head+1;inspecting=1;break;}
                    status="LAST FRAME.";
                    frame=0;
                    continue;
                }
                if(playing && next && next->tick==head){
                    fprintf(stderr,"viewer review caught up tick=%u\n",head);
                    break;
                }
                if(next)want=next->tick;
            }else if(step==FC_INSPECT_PREVIOUS){
                const fc_replay_picture *current=fc_replay_frames_find(recent,at.tick);
                want=current?current->previous:history.previous;
                if(!want){status="FIRST FRAME.";continue;}
                frame=1;
            }else if(step==FC_INSPECT_REWIND){
                if(!back.tick){status="FIRST FRAME.";continue;}
                choice=REVIEW_BACK;
                frame=1;
            }else if(step==FC_INSPECT_COMPARE){
                frame=1;
                choice=REVIEW_COMPARE;
            }else if(step==FC_INSPECT_NOTE)choice=REVIEW_NOTE;
            else if(step==FC_INSPECT_MARK)choice=REVIEW_MARK;
            else{status=step<0?"FRAME UNAVAILABLE.":"";continue;}
        }
        if(choice==REVIEW_COMPARE){
            /* Cached pictures hold just one renderer's view. Restart at
               the cursor, keeping pending notes and speed with the owner.
               An armed miss already tried this input. Never loop on it. */
            if(at.tick && at.tick==head && fc_scene_compare_ready(at.tick)){
                int result=fc_panel_compare_replay(fc_appearance(),fc_scene_texture(),owner_check);
                if(!result){quit=1;break;}
                if(result>0){status="";continue;}
            }else if(at.tick && (at.tick!=head || at.tick!=armed_tick) &&
                     (fc_scene_active() || fc_scene_can_switch())){
                request_rewind(head,at,selected,WATCH_COMPARE|(frame?WATCH_INSPECT:0));
                quit=1;
                break;
            }
            status="THIS FRAME CANNOT BE COMPARED.";
            frame=0;
            continue;
        }
        if(choice==REVIEW_NOTE || choice==REVIEW_MARK){
            if(add_mark(at,choice==REVIEW_NOTE)){
                status=choice==REVIEW_NOTE?"NOTE ADDED.":"BOOKMARK ADDED.";
                selected=0;
            }else status="";
            continue;
        }
        if(choice==REVIEW_BACK){want=back.tick;when=back.elapsed;}
        if(want>head){
            selected_mark=mark;
            target=want;
            target_time=when;
            break;
        }
        const fc_replay_picture *picture=fc_replay_frames_find(recent,want);
        if(show_recent(picture)){
            if(!playing){
                fprintf(stderr,"viewer recent from=%u target=%u inspect=%d speed=%s bytes=%zu\n",
                    at.tick,want,frame,rates[rate].label,fc_replay_frames_bytes(recent));
                fprintf(stderr,"viewer paused tick=%u target=1\n",want);
            }
            at=(fc_watch_point){.tick=picture->tick,.elapsed=picture->elapsed};
            selected=mark;
            status=mark?"BOOKMARK REACHED.":choice==REVIEW_BACK?"REWOUND.":"";
            continue;
        }
        /* For an older picture or a missing renderer, ask the owner
           for one clean seek. The owner retains all edits meanwhile. */
        if(want && want<head){
            request_rewind(head,(fc_watch_point){.tick=want,.elapsed=when},mark,frame);
            quit=1;
            break;
        }
        status="FRAME UNAVAILABLE.";
        frame=0;
        playing=0;
    }
    fc_panel_pause_end();
    fc_watch_silence(quit || target || rate!=NORMAL_RATE);
    if(mixer)fc_watch_hold_audio(0);
    deadline=0;
    if(quit || fc_window_close_requested() || owner_closed())leave_viewer(FC_WATCH_STOPPED);
}
void fc_watch_poll(unsigned tick){
    if(!viewer || stopping)return;
    if(!started){
        started=1;
        viewer->result=FC_WATCH_FAILED;
        fc_screen_player.opening_input=viewer_input;
    }
    if(finished)leave_viewer(viewer->result);
    if(cancel_loading || owner_closed() || fc_window_close_requested())leave_viewer(FC_WATCH_STOPPED);
    /* Input polling precedes the throttled swap. Flush the complete
       picture, or let its unlock below satisfy the pause request. */
    if(tick && pause_requested && tick==history.latest && !omitted){
        fc_screen_present();
        pause_viewer(tick,0);
    }
}
/* The back buffer is complete, including both cameras. The last input
   can be followed immediately by a dialog or window shutdown. Waiting
   for another input or swap could miss this picture entirely. */
void fc_watch_picture(unsigned tick,const uint8_t *pixels){
    if(!viewer || stopping || !tick)return;
    fc_watch_remember(&history,tick,elapsed);
    if(outside_cache(tick))discard_recent();
    else remember_picture(tick,pixels);
    if(omitted)return;
    if(!pause_requested && preview_only(tick)){
        /* The HD image is ready now. Classic presents its primary
           surface at the ordinary flip after this unlock. */
        if(fc_scene_active())fc_screen_present();
        next_preview=SDL_GetTicks()+PREVIEW_MS;
    }
    if(!pause_requested && !fc_watch_picture_due(tick,target,selected_mark || comparing))return;
    if(fc_scene_active())fc_screen_present();
    else fc_panel_game_frame(pixels,640,480,1280,16);
    pause_viewer(tick,!pause_requested);
}
void fc_watch_step(unsigned tick,unsigned delta){
    if(!viewer || stopping)return;
    /* A pause during a skipped presentation forces the next input to draw.
       If that input has no picture, pause before consuming another one.
       Bookmarks and comparisons must stop on their exact input. */
    if(target && tick>1 && ((pause_requested && !omitted) || ((selected_mark || comparing) && tick>target))){
        fc_screen_present();
        pause_viewer(tick-1,!pause_requested);
    }
    elapsed+=delta;
    last_tick=tick;
    omitted=!pause_requested && preview_only(tick) && SDL_GetTicks()<next_preview;
    fc_scene_viewer_step(tick,omitted);
    armed_tick=!omitted && (pause_requested || tick==target)?tick:0;
    fc_scene_compare_arm(armed_tick!=0);
    if(target)return;
    /* 300 clock units per second. Accumulate sub-millisecond fractions
       and abandon accumulated lag, never catch up by dropping inputs. */
    uint64_t now=SDL_GetTicks()*300;
    if(!deadline || now>deadline+30000)deadline=now;
    else deadline+=(uint64_t)delta*rates[rate].ms;
    if(deadline>now)SDL_Delay((Uint32)((deadline-now)/300));
}
void fc_watch_finish(int completed){
    if(!viewer || stopping)return;
    discard_recent();
    if(completed){
        /* This can run during shutdown. Never open a modal window here. */
        finished=1;
        viewer->result=target?FC_WATCH_NO_PICTURE:FC_WATCH_ENDED;
        /* End normally reaches the last input. If the recording ended
           without drawing it, let the owner return to the last complete
           picture once. Never redirect a bookmark or retry a restart. */
        if(target && !selected_mark && !rewinding && !inspecting && history.count &&
           history.latest<target && target<=last_tick && !fc_window_close_requested()){
            unsigned tail=(history.first+history.count-1)%FC_WATCH_HISTORY;
            fc_watch_point last={.tick=history.latest,.elapsed=history.pictures[tail].elapsed};
            request_rewind(last_tick,last,0,0);
            viewer->result=FC_WATCH_STOPPED;
        }
    }else if(fc_window_close_requested())viewer->result=FC_WATCH_STOPPED;
}
