/* Manual, local-only evidence. Keep no video ring. Only the game thread
   reads the scene or records an event. A worker owns one copied surface
   and its metadata until joined, never a pointer into game memory. */
#include "live_report.h"
#include "ui/frontend.h"
#include "rendering/opengl/appearance.h"
#include "rendering/scene.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "platform/win_output.h"
#else
#include <limits.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#define MAX_PATH PATH_MAX
#define FC_OUTPUT_CAP PATH_MAX
#endif
enum { HISTORY=96 };
static struct {
    unsigned visit,serial,used,next;
    char archive[16],sha[65];
    fc_report_sample samples[HISTORY];
    int pressed,requested,skipped;
    const char *status;
} live;

static struct {
    SDL_Thread *thread;
    SDL_AtomicInt done;
    SDL_Surface *pixels;
    fc_report_display display;
    unsigned count,appearance,texture,serial,visit;
    int probe;
    fc_report_sample samples[HISTORY];
    char dir[MAX_PATH],engine[65],recording[160],archive[16],sha[65];
} job;

static void json_text(FILE *f,const char *s){
    fputc('"',f);
    for(;*s;s++){
        unsigned char c=(unsigned char)*s;
        if(c=='\\'||c=='"')fputc('\\',f);
        fputc(c>=32 && c<127?c:'?',f);
    }
    fputc('"',f);
}

/* The caller supplies the probe directory. Only engine-generated names
   are eligible for the extended game-directory path. */
static int report_path(const char *suffix,fc_report_char path[FC_OUTPUT_CAP]){
    char relative[MAX_PATH];
    int n=snprintf(relative,sizeof relative,"%s%s",job.dir,suffix);
    if(n<1 || (size_t)n>=sizeof relative)return 0;
#ifdef _WIN32
    if(job.probe)return MultiByteToWideChar(CP_ACP,0,relative,-1,path,FC_OUTPUT_CAP)>0;
    return fc_output_path(relative,path);
#else
    strcpy(path,relative);
    return 1;
#endif
}

static int save_report(void){
    fc_report_display *d=&job.display;
    SDL_Surface *src=job.pixels;
    fc_report_char file[FC_OUTPUT_CAP],staging[FC_OUTPUT_CAP];
    char sha[65];
    /* Private launch directory, then a new directory per report. Refuse an
       existing name. A partial write has no completed report.json. */
    if(!report_path("/report.json.tmp",staging) || !report_path("",file))return 0;
#ifdef _WIN32
    if(!CreateDirectoryW(file,NULL))return 0;
#else
    if(mkdir(file,0700))return 0;
#endif
    SDL_Surface *rgb=SDL_ConvertSurface(src,SDL_PIXELFORMAT_RGB24);
    if(!rgb)return 0;
    if(d->hd){
        /* OpenGL and the software frame have opposite row order. */
        for(int y=0;y<rgb->h/2;y++){
            Uint8 *a=(Uint8*)rgb->pixels+y*rgb->pitch;
            Uint8 *b=(Uint8*)rgb->pixels+(rgb->h-1-y)*rgb->pitch;
            for(int i=0;i<rgb->pitch;i++){Uint8 tmp=a[i];a[i]=b[i];b[i]=tmp;}
        }
    }
#ifdef _WIN32
    char utf8[3*FC_OUTPUT_CAP];
    int ok=report_path("/frame.bmp",file) &&
           WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,file,-1,utf8,sizeof utf8,NULL,NULL) &&
           SDL_SaveBMP(rgb,utf8);
#else
    int ok=report_path("/frame.bmp",file) && SDL_SaveBMP(rgb,file);
#endif
    SDL_DestroySurface(rgb);
    if(!ok || !fc_report_digest(file,sha))return 0;
#ifdef _WIN32
    FILE *f=_wfopen(staging,L"wb");
#else
    FILE *f=fopen(staging,"wbx");
#endif
    if(!f)return 0;
    fprintf(f,"{\"version\":2,\"visit\":%u,\"serial\":%u,\"engine\":\"%s\","
            "\"archive\":\"%s\",\"mission_sha256\":\"%s\",\"recording\":",
            job.visit,job.serial,job.engine,job.archive,job.sha);
    json_text(f,job.recording);
    fprintf(f,",\"frame_sha256\":\"%s\",\"width\":%d,\"height\":%d,"
            "\"window\":[%d,%d],\"output\":[%d,%d],\"appearance\":%u,\"texture\":%u,"
            "\"hd\":%d,\"wide\":%d,\"msaa\":%d,\"device\":",
            sha,src->w,src->h,d->window_w,d->window_h,d->output_w,d->output_h,
            job.appearance,job.texture,d->hd,d->wide,d->msaa);
    json_text(f,d->device);
    fputs(",\"submissions\":[\n",f);
    for(unsigned i=0;i<job.count;i++){
        const fc_report_sample *s=&job.samples[i];
        fprintf(f,"%s{\"tick\":%u,\"update\":%u,\"clock\":%u,\"delta\":%u,"
                "\"gap_us\":%u,\"update_draw_us\":%u,\"draw_submit_us\":%u,"
                "\"media_id\":%u,\"media_origin\":%u,\"media_flags\":%u}\n",
                i?",":"",s->tick,s->update,s->clock,s->delta,s->gap_us,s->update_draw_us,
                s->draw_submit_us,s->media_id,s->media_origin,s->media_flags);
    }
    fputs("]}\n",f);
    ok=!ferror(f);
    if(fclose(f) || !ok)return 0;
    if(!report_path("/report.json",file))return 0;
#ifdef _WIN32
    return MoveFileW(staging,file)!=0;
#elif defined(__APPLE__)
    return !renamex_np(staging,file,RENAME_EXCL);
#else
    return !renameat2(AT_FDCWD,staging,AT_FDCWD,file,RENAME_NOREPLACE);
#endif
}

static int SDLCALL write_report(void *unused){
    (void)unused;
    int ok=save_report();
    SDL_DestroySurface(job.pixels);
    SDL_SetAtomicInt(&job.done,1);
    return ok;
}

static void reap(int wait){
    if(!job.thread || (!wait && !SDL_GetAtomicInt(&job.done)))return;
    int ok=0;
    SDL_WaitThread(job.thread,&ok);
    job.thread=NULL;
    live.status=!ok?"REPORT FAILED. CHECK DISK SPACE AND PERMISSIONS.":
                live.skipped?"ONE SAVED. BUSY DURING NEXT REQUEST. TRY AGAIN.":
                "REPORT SAVED IN OPENFCENGINE-LOGS.";
    fprintf(stderr,"live-report id=%u serial=%u tick=%u saved=%d folder=%s\n",
            job.visit,job.serial,job.samples[job.count-1].tick,ok,job.dir);
}

void fc_report_cancel(void){
    live.pressed=live.requested=0;
}

void fc_report_finish(void){
    reap(1);
    memset(&live,0,sizeof live);
}

void fc_report_visit(unsigned id,const char *archive,const char *sha){
    fc_report_finish();
    live.visit=id;
    snprintf(live.archive,sizeof live.archive,"%s",archive);
    snprintf(live.sha,sizeof live.sha,"%s",sha);
}

int fc_report_key(int down,int playing){
    if(!down){
        int claimed=live.pressed;
        live.pressed=0;
        return claimed;
    }
    if(!playing || !live.visit)return 0;
    if(!live.pressed)live.requested=1;
    live.pressed=1;
    return 1;
}

const char *fc_report_status(int stick_shortcut,int report_f9){
    reap(0);
    if(job.thread)return "SAVING REPORT IN OPENFCENGINE-LOGS...";
    if(live.status)return live.status;
    if(report_f9)return stick_shortcut?"IN PLAY   F9 OR BOTH STICKS   SAVE FRAME REPORT":
                                      "IN PLAY   F9   SAVE FRAME REPORT";
    return stick_shortcut?"IN PLAY   F8 OR BOTH STICKS   SAVE FRAME REPORT":
                          "IN PLAY   F8   SAVE FRAME REPORT";
}

void fc_report_submit(fc_report_sample s,const uint8_t *px,int pitch,
                      const char *probe_dir,const char *engine,const char *recording){
    reap(0);
    live.samples[live.next]=s;
    live.next=(live.next+1)%HISTORY;
    if(live.used<HISTORY)live.used++;
    if(!live.requested)return;
    live.requested=0;
    if(recording)fc_record_bookmark();
    if(job.thread){
        live.skipped=1;
        fprintf(stderr,"live-report skipped busy id=%u tick=%u\n",live.visit,s.tick);
        return;
    }
    live.skipped=0;
    memset(&job,0,sizeof job);
    job.serial=++live.serial;
    job.visit=live.visit;
    job.count=live.used;
    job.appearance=fc_appearance();
    job.texture=fc_scene_texture();
    for(unsigned i=0;i<live.used;i++)
        job.samples[i]=live.samples[(live.next+HISTORY-live.used+i)%HISTORY];
    snprintf(job.archive,sizeof job.archive,"%s",live.archive);
    snprintf(job.sha,sizeof job.sha,"%s",live.sha);
    snprintf(job.engine,sizeof job.engine,"%s",engine);
    if(recording)snprintf(job.recording,sizeof job.recording,"%s",recording);
    job.probe=probe_dir!=NULL;
    const char *logs=job.probe?probe_dir:fc_session_logs();
    int n=logs?snprintf(job.dir,sizeof job.dir,"%s/report-%u-%u",logs,job.visit,job.serial):0;
    if(n>0 && n<(int)sizeof job.dir && fc_texture_user_mode(job.texture)){
        job.pixels=fc_report_pixels(&job.display,px,pitch);
        if(job.pixels){
            job.thread=SDL_CreateThread(write_report,"report",NULL);
            if(job.thread)return;
            SDL_DestroySurface(job.pixels);
        }
    }
    live.status="REPORT FAILED. CHECK LOG FOLDER AND VIDEO.";
    fprintf(stderr,"live-report failed id=%u serial=%u tick=%u\n",job.visit,job.serial,s.tick);
}
