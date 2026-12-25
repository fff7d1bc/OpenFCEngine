/* Playback owns a fresh simulation. No save/load round trip, no borrowed
   player pointers, no additional recording. One unnamed mapping carries
   the selected catalog entry to our own child and new observations back. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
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
#include "win32hle.h"
#include "replay_session.h"
#include "replay_bookmarks.h"
#include "replay_viewer.h"
#include "gameplay/missions/progress_layout.h"
#include "gameplay/missions/mission_slots.h"
#include "maps/custom.h"
#include "ui/frontend.h"
#include "platform/window_mode.h"
#include "rendering/scene.h"
#include "input/pad.h"

int fc_file_identity(const char *,char [65]);
extern int (*fc_opening_input)(const SDL_Event *);

enum { SIGNATURE=0x46565731 };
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
    unsigned selected;
    fc_replay_details details;
    fc_watch_edits edits;
} watch_session;

static watch_session *viewer;
static int stopping,finished,inspecting;
static unsigned target,selected_mark,last_tick;
static uint64_t elapsed;

/* Values are milliseconds per 300 recorded clock units. Only presentation
   waits change. The input, clock and delta reaching the game stay intact. */
enum { NORMAL_RATE=2 };
static const struct { const char *label; unsigned ms; } rates[]={
    {"0.25X",4000},{"0.5X",2000},{"NORMAL",1000},{"2X",500},{"4X",250}
};
static unsigned rate=NORMAL_RATE;

int fc_watching(void){return viewer!=NULL;}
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
            if(!cancel_child(s))hle_post_message(hle_first_hwnd(),0x10,0,0);
        }
    }
    if(fc_window_close_requested())cancel_child(s);
}
static int child_result(const watch_session *s,int failed,fc_watch_edits *edits){
    int status=s->result;
    if(failed && status!=FC_WATCH_MISSING && status!=FC_WATCH_INCOMPATIBLE)status=FC_WATCH_FAILED;
    if(s->edits.count<=FC_REPLAY_MARK_LIMIT)*edits=s->edits;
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
    if(!winport_exe_path(image,sizeof image))return 0;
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
    s->entry=*entry;
    s->selected=selected;
    s->details=*details;

    int mixer=fc_watch_hold_audio(1);
    fc_pad_pump(FC_PAD_OFF);
    SDL_HideWindow(window);
    int status=run_child(channel,s,seek,edits);
    SDL_ShowWindow(window);
    SDL_RaiseWindow(window);
    if(mixer)fc_watch_hold_audio(0);
    fc_pad_pump(FC_PAD_OFF);
    unmap_session(s);
    close_channel(channel);
    return status;
}
FILE *fc_watch_open(const char *token){
    watch_session *s=receive_session(token);
    if(!s)return NULL;
    if(s->signature!=SIGNATURE || s->edits.count ||
       s->details.count>FC_REPLAY_MARK_LIMIT || s->details.count>s->details.total ||
       s->selected>s->details.count || fc_watch_mark_tick(&s->details,s->selected)>s->details.ticks ||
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
    selected_mark=s->selected;
    target=fc_watch_mark_tick(&s->details,selected_mark);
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
static int viewer_input(const SDL_Event *event){
    switch(event->type){
    case SDL_EVENT_KEY_DOWN:
        if(!event->key.repeat && !(event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT))){
            SDL_Scancode key=event->key.scancode;
            if(!last_tick && key==SDL_SCANCODE_ESCAPE)cancel_loading=1;
            if(key==SDL_SCANCODE_ESCAPE || key==SDL_SCANCODE_SPACE || key==SDL_SCANCODE_PAUSE)
                pause_requested=1;
            if(key==SDL_SCANCODE_F8)mark_requested=pause_requested=1;
        }
        return 1;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if(fc_pad_enabled() && SDL_GetKeyboardFocus()==fc_game_window() &&
           event->gbutton.button==SDL_GAMEPAD_BUTTON_START){
            if(!last_tick)cancel_loading=1;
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
static void leave_viewer(int result){
    stopping=1;
    viewer->result=result;
    fprintf(stderr,"viewer leaving result=%d marks=%u\n",result,viewer->edits.count);
    hle_exit(0);
}
static int owner_check(void *unused){
    (void)unused;
    return owner_closed()?-1:0;
}
static int add_mark(unsigned tick,int note){
    fc_watch_edits *edits=&viewer->edits;
    if(viewer->details.total>=FC_REPLAY_MARK_LIMIT-edits->count)return 0;
    fc_replay_mark *mark=&edits->marks[edits->count];
    *mark=(fc_replay_mark){.tick=tick,.elapsed=elapsed};
    if(note && !fc_panel_note(mark->text,sizeof mark->text,owner_check))return 0;
    ++edits->count;
    fprintf(stderr,"viewer bookmark tick=%u text=%d\n",tick,note);
    return 1;
}
void fc_watch_drift(unsigned tick){
    if(!viewer || viewer->edits.drift || !tick)return;
    viewer->edits.drift=tick;
    fprintf(stderr,"viewer state differs tick=%u\n",tick);
}
static void pause_viewer(unsigned tick,int reached){
    fprintf(stderr,"viewer paused tick=%u target=%d\n",tick,reached);
    const fc_replay_details *d=&viewer->details;
    fc_watch_edits *edits=&viewer->edits;
    int mixer=fc_watch_hold_audio(1),quit=0;
    fc_panel_pause_begin();
    const char *status=reached && !inspecting?"BOOKMARK REACHED.":"";
    if(mark_requested && add_mark(tick,0))status="BOOKMARK ADDED.";
    mark_requested=pause_requested=0;
    target=0;
    fc_pause_bookmarks marks=fc_watch_bookmarks_at(d,tick,selected_mark);
    char note[104]="\n";
    if(marks.note)wrap_note(note,marks.note);
    selected_mark=0;
    enum { RESUME, MARK, NOTE, FRAME, SPEED, NEXT_MARK, STOP, CHOICES };
    int focus=RESUME;
    for(;;){
        int frame=inspecting;
        if(frame)inspecting=0;
        else{
            char body[480],warning[64];
            snprintf(warning,sizeof warning,"PLAYBACK DIFFERS FROM TICK %u.",edits->drift);
            unsigned sec=(unsigned)(elapsed/300),total=(unsigned)(d->elapsed/300);
            int full=d->total>=FC_REPLAY_MARK_LIMIT-edits->count;
            snprintf(body,sizeof body,
                "%02u:%02u.%02u / %02u:%02u     TICK %u\n%s\n%s\n%s\n%s",
                sec/60,sec%60,(unsigned)(elapsed%300/3),total/60,total%60,tick,
                full?"BOOKMARK LIMIT REACHED.":status,note,
                edits->drift?warning:rate!=NORMAL_RATE?"SOUND OFF UNTIL SPEED RETURNS TO NORMAL.":
                    edits->count?"NEW MARKS SAVE TO ONE COPY ON RETURN.":
                                 "YOUR ORIGINAL RECORDING STAYS INTACT.",
                "IN VIEW FRAME    RIGHT STEPS    ESC RETURNS");
            fc_panel menu={"REPLAY PAUSED",body,CHOICES,focus,
                {"RESUME","ADD BOOKMARK","ADD NOTE","VIEW FRAME","SPEED","NEXT BOOKMARK","STOP REPLAY"},
                (full?(1u<<MARK)|(1u<<NOTE):0)|(marks.next_row?0:1u<<NEXT_MARK)};
            fc_panel_values values={.cells=6,.row={[SPEED]=rates[rate].label}};
            int action=fc_panel_settings(&menu,&values,owner_check,NULL);
            if(action<0 || fc_window_close_requested() || owner_closed())break;
            int choice=action%FC_REVERSE;
            if(choice==SPEED){
                unsigned n=SDL_arraysize(rates);
                rate=(rate+(action/FC_REVERSE==1?n-1:1))%n;
                fprintf(stderr,"viewer speed=%s tick=%u\n",rates[rate].label,tick);
                focus=SPEED;
                continue;
            }
            if(action>=FC_REVERSE){focus=choice;continue;}
            focus=RESUME;
            if(choice==RESUME)break;
            if(choice==STOP){quit=1;break;}
            if(choice==NEXT_MARK){
                selected_mark=marks.next_row;
                target=fc_watch_mark_tick(d,selected_mark);
                break;
            }
            if(choice==MARK || choice==NOTE){
                if(add_mark(tick,choice==NOTE))status=choice==NOTE?"NOTE ADDED.":"BOOKMARK ADDED.";
                else status="";
            }
            if(choice!=FRAME)continue;
        }
        int step=fc_panel_inspect_frame(owner_check);
        if(step>0 && tick<d->ticks){
            inspecting=1;
            target=tick+1;
            break;
        }
        if(step<0)status="FRAME UNAVAILABLE.";
        else if(step>0)status="LAST FRAME.";
        else status="";
        if(fc_window_close_requested() || owner_closed())break;
    }
    fc_panel_pause_end();
    fc_watch_silence(target || rate!=NORMAL_RATE);
    if(mixer)fc_watch_hold_audio(0);
    deadline=0;
    if(quit || fc_window_close_requested() || owner_closed())leave_viewer(FC_WATCH_STOPPED);
}
void fc_watch_poll(unsigned tick){
    if(!viewer || stopping)return;
    if(!started){
        started=1;
        viewer->result=FC_WATCH_FAILED;
        fc_opening_input=viewer_input;
    }
    if(finished)leave_viewer(viewer->result);
    if(cancel_loading || owner_closed() || fc_window_close_requested())leave_viewer(FC_WATCH_STOPPED);
    if(tick && pause_requested)pause_viewer(tick,0);
}
/* The back buffer is complete, including both cameras. The last input
   can be followed immediately by a dialog or window shutdown. Waiting
   for another input or swap could miss this picture entirely. */
void fc_watch_picture(unsigned tick,const uint8_t *pixels){
    if(!viewer || stopping || !target || tick!=target)return;
    if(fc_scene_active())hle_screen_present();
    else fc_panel_game_frame(pixels,640,480,1280,16);
    pause_viewer(tick,1);
}
void fc_watch_step(unsigned tick,unsigned delta){
    if(!viewer || stopping)return;
    /* A non-drawing input can leave the previous picture on screen. */
    if(target && tick>target){
        hle_screen_present();
        pause_viewer(tick-1,1);
    }
    elapsed+=delta;
    last_tick=tick;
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
    if(completed){
        /* This can run inside ExitProcess. Never open a modal window here. */
        finished=1;
        viewer->result=target?FC_WATCH_NO_PICTURE:FC_WATCH_ENDED;
    }else if(fc_window_close_requested())viewer->result=FC_WATCH_STOPPED;
}
