/* Keep host filesystem paths separate from the virtual C: drive. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <fcntl.h>
#include <io.h>
#include "win_output.h"
#else
#include <locale.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <SDL3/SDL.h>
#define MAX_PATH PATH_MAX
#include "posix_digest.h"
#endif
#include <stdio.h>
#include <string.h>
#include "core/app_title.h"
#include "winport.h"
#include "stock.h"
#include "gameplay/missions/mission_slots.h"

#define LOG_ROOT "OpenFCEngine-logs"
#define SESSION_FILE "session.log"
#define SESSION_ID "pc-%04d%02d%02d-%02d%02d%02d-%03d-%lu"

static char session_logs[MAX_PATH];
const char *fc_session_logs(void){return session_logs[0]?session_logs:NULL;}
/* The guest already resolves names component by component. Check the
   physical spelling separately before boot so a case-sensitive directory
   cannot give our hash check and guest two different files. Inputs here
   are fixed relative ASCII names from the supported edition. */
#ifdef _WIN32
static int data_path(const char *file,char path[MAX_PATH]){
    path[0]=0;
    const char *part=file;
    for(;;){
        const char *sep=strchr(part,'/');
        size_t len=sep?(size_t)(sep-part):strlen(part),at=strlen(path);
        if(!len || at+len+2>MAX_PATH)return 0;
        strcpy(path+at,"*");
        WIN32_FIND_DATAA row;
        HANDLE dir=FindFirstFileA(path,&row);
        if(dir==INVALID_HANDLE_VALUE)return 0;
        unsigned count=0;
        DWORD attrs=0;
        do {
            if(strlen(row.cFileName)==len && !_strnicmp(part,row.cFileName,len)){
                count++;
                memcpy(path+at,row.cFileName,len+1);
                attrs=row.dwFileAttributes;
            }
        }while(FindNextFileA(dir,&row));
        DWORD err=GetLastError();
        FindClose(dir);
        if(count>1){
            fprintf(stderr,"ambiguous game path file=%s component=%.*s matches=%u\n",
                    file,(int)len,part,count);
            return -1;
        }
        if(count!=1 || err!=ERROR_NO_MORE_FILES || !!sep!=!!(attrs&FILE_ATTRIBUTE_DIRECTORY))return 0;
        if(!sep)return 1;
        strcpy(path+at+len,"/");
        part=sep+1;
    }
}
#else
static int data_path(const char *file,char path[MAX_PATH]){
    path[0]=0;
    for(const char *part=file;;){
        const char *sep=strchr(part,'/');
        size_t len=sep?(size_t)(sep-part):strlen(part),at=strlen(path);
        if(!len || at+len+2>MAX_PATH)return 0;
        DIR *dir=opendir(at?path:".");
        if(!dir)return 0;
        unsigned count=0;
        errno=0;
        struct dirent *row;
        while((row=readdir(dir))){
            if(strlen(row->d_name)==len && !strncasecmp(part,row->d_name,len)){
                count++;
                memcpy(path+at,row->d_name,len+1);
            }
        }
        int err=errno;
        closedir(dir);
        if(count>1)return -1;
        struct stat st;
        if(err || count!=1 || stat(path,&st))return 0;
        if(!sep)return S_ISREG(st.st_mode);
        if(!S_ISDIR(st.st_mode))return 0;
        strcpy(path+at+len,"/");
        part=sep+1;
    }
}
#endif
int fc_has_legacy_controls(void){
    char path[MAX_PATH];
    return data_path("controls.txt",path)==1;
}
#ifdef _WIN32
static int data_digest(FILE *f,unsigned char *block,unsigned size,char hex[65]) {
    if (!f && !block) return 0;
    BCRYPT_ALG_HANDLE alg=NULL;
    BCRYPT_HASH_HANDLE hash=NULL;
    unsigned char buf[16384], digest[32];
    int ok=0;
    if (BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0) ||
        BCryptCreateHash(alg,&hash,NULL,0,NULL,0,0)) goto done;
    if (f) {
        size_t n;
        while ((n=fread(buf,1,sizeof buf,f))>0)
            if(BCryptHashData(hash,buf,(ULONG)n,0)) goto done;
        if (ferror(f)) goto done;
    } else if (BCryptHashData(hash,block,size,0)) goto done;
    if (BCryptFinishHash(hash,digest,sizeof digest,0)) goto done;
    for(int i=0;i<32;i++) snprintf(hex+2*i,3,"%02x",digest[i]);
    ok=1;
done:
    if(hash) BCryptDestroyHash(hash);
    if(alg) BCryptCloseAlgorithmProvider(alg,0);
    return ok;
}
#else
static int data_digest(FILE *f,unsigned char *block,unsigned size,char hex[65]){
    fc_digest ctx;
    unsigned char buf[16384],digest[32];
    if(!fc_digest_begin(&ctx))return 0;
    int ok=1;
    if(f){
        size_t n;
        while(ok && (n=fread(buf,1,sizeof buf,f))>0)
            ok=fc_digest_write(&ctx,buf,(unsigned)n);
        ok=ok && !ferror(f);
    }else ok=block && fc_digest_write(&ctx,block,size);
    if(!fc_digest_finish(&ctx,digest) || !ok)return 0;
    for(unsigned i=0;i<sizeof digest;i++)snprintf(hex+i*2,3,"%02x",digest[i]);
    return 1;
}
#endif
int fc_stream_digest(FILE *f,char hex[65]) {
    return data_digest(f,NULL,0,hex);
}
#include "audio/menu_audio.h"

FcAudioStatus fc_check_menu_samples(unsigned char *bytes,unsigned size,const char *expected) {
    char actual[65];
    if (!data_digest(NULL,bytes,size,actual)) return FC_AUDIO_CHECK_FAILED;
    return !strcmp(actual,expected) ? FC_AUDIO_READY : FC_AUDIO_MISMATCH;
}
/* Return the remedy to show on a failed data-only launch. A disk error
   should never send a player looking for a different edition. */
static const char *read_installed_data(const char *file) {
    char path[MAX_PATH];
    const char *unreadable="Check read access to FCopLAPD.exe and try again.";
    int found=data_path(file,path);
    if(found<0)return "Several names match FCopLAPD.exe. Keep one original file in this folder.";
#ifdef _WIN32
    if(!found)return "Place the original FCopLAPD.exe from the English PC installation or CD beside the engine.";
#else
    if(!found)return "Place the original FCopLAPD.exe from the English PC installation or CD beside the engine or set FC_GAME_DIR to the game directory.";
#endif
    FILE *stream=fopen(path,"rb");
    if(!stream)return unreadable;
    const char *samples=NULL;
    FcAudioStatus result=fc_read_installed_data(stream,&samples);
    if (fclose(stream) || result==FC_AUDIO_UNREADABLE) return unreadable;
    if (result==FC_AUDIO_MISMATCH)
        return "This file does not match the supported English PC or CD version. "
               "Restore the unmodified FCopLAPD.exe.";
    if (result!=FC_AUDIO_READY) return "Could not verify the menu sounds. Restart the engine and try again.";
    fprintf(stderr,"installed startup data sha256=%s\n",samples);
    return NULL;
}
static int hash_and_close(FILE *f,char hex[65]){
    if(!f)return 0;
    int ok=fc_stream_digest(f,hex);
    fclose(f);
    return ok;
}
#ifdef _WIN32
int fc_report_digest(const wchar_t *file,char hex[65]){
    return hash_and_close(_wfopen(file,L"rb"),hex);
}
#else
int fc_report_digest(const char *file,char hex[65]){
    return hash_and_close(fopen(file,"rb"),hex);
}
#endif
int fc_file_identity(const char *file, char hex[65]) {
    char path[MAX_PATH];
    if(data_path(file,path)!=1)return 0;
    return hash_and_close(fopen(path,"rb"),hex);
}
/* Start checks only the selected archive, including replacements installed
   since launch. PC missions begin with the 24-byte CTRL record. Some
   editors exclude that record from the first length, so allow trailing
   bytes. This detects obvious truncation, not corrupt nested resources. */
const char *fc_mission_problem(const char *name){
    char file[64],path[MAX_PATH];
    if(!name)return "INVALID MISSION SELECTION.";
    snprintf(file,sizeof file,"missions/%s",name);
    int found=data_path(file,path);
    if(found<0)return "DUPLICATE FILENAMES. KEEP ONLY ONE COPY.";
    FILE *f=found?fopen(path,"rb"):NULL;
    if(!f)return "FILE MISSING OR UNREADABLE.";
    uint32_t header[6];
    int read=fread(header,1,sizeof header,f)==sizeof header;
#ifdef _WIN32
    __int64 size=_filelengthi64(_fileno(f));
#else
    off_t size=winport_file_size(fileno(f));
#endif
    fclose(f);
    if(!read || memcmp(header,"LRTC",4) || header[1]!=sizeof header)
        return "INVALID PC MISSION HEADER.";
    uint64_t declared=(uint64_t)header[3]+header[4]+header[5];
    if(size<0 || declared<sizeof header || declared>(uint64_t)size)
        return "INCOMPLETE PC MISSION FILE.";
    return NULL;
}
#ifdef _WIN32
void fc_process_snapshot(void) {
    PROCESS_MEMORY_COUNTERS_EX info={0};
    info.cb=sizeof info;
    HANDLE self=GetCurrentProcess();
    DWORD handles=0;
    int threads=-1;
    if(!GetProcessMemoryInfo(self,(PROCESS_MEMORY_COUNTERS*)&info,sizeof info))
        info.WorkingSetSize=info.PrivateUsage=0;
    if(!GetProcessHandleCount(self,&handles)) handles=0;
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);
    if(snapshot!=INVALID_HANDLE_VALUE){
        THREADENTRY32 th={0};
        th.dwSize=sizeof th;
        if(Thread32First(snapshot,&th)){
            threads=0;
            do { if(th.th32OwnerProcessID==GetCurrentProcessId()) threads++; }
            while(Thread32Next(snapshot,&th));
        }
        CloseHandle(snapshot);
    }
    fprintf(stderr,"os_handles=%lu os_threads=%d working_kib=%llu private_kib=%llu\n",
            (unsigned long)handles,threads,(unsigned long long)info.WorkingSetSize/1024,
            (unsigned long long)info.PrivateUsage/1024);
}
static int startup_error(int probe,const char *detail,const char *advice){
    char msg[512];
    snprintf(msg,sizeof msg,"%s\n\n%s",detail,advice);
    fprintf(stderr,"startup failed %s %s\n",detail,advice);
    if(!probe) MessageBoxA(NULL,msg,FC_PC_APP_BUILD_TITLE,MB_OK|MB_ICONERROR);
    return 0;
}
static int game_directory(const WCHAR *module) {
    WCHAR path[4096],alias[4096];
    const WCHAR *end=wcsrchr(module,L'\\');
    if(!end) return 0;
    size_t len=(size_t)(end-module)+1;
    if(len>=_countof(path)) return 0;
    memcpy(path,module,len*sizeof *path);
    path[len]=0;
    /* The guest drive uses narrow paths. Prefer a short alias when the
       current code page loses characters in the installation path. */
    BOOL replaced=FALSE;
    if(GetACP()!=CP_UTF8 && WideCharToMultiByte(CP_ACP,WC_NO_BEST_FIT_CHARS,path,-1,NULL,0,NULL,&replaced) && replaced){
        DWORD n=GetShortPathNameW(path,alias,4096);
        if(n && n<4096 && SetCurrentDirectoryW(alias)) return 1;
    }
    return SetCurrentDirectoryW(path)!=0;
}
static void open_session_log(void){
    SYSTEMTIME st;
    GetSystemTime(&st);
    char name[128];
    snprintf(name,sizeof name,LOG_ROOT "/" SESSION_ID,st.wYear,st.wMonth,
             st.wDay,st.wHour,st.wMinute,st.wSecond,st.wMilliseconds,GetCurrentProcessId());
    wchar_t file[FC_OUTPUT_CAP];
    if(!fc_output_path(LOG_ROOT,file))return;
    if(!CreateDirectoryW(file,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS)return;
    DWORD attrs=GetFileAttributesW(file);
    if(attrs==INVALID_FILE_ATTRIBUTES || !(attrs&FILE_ATTRIBUTE_DIRECTORY) ||
       (attrs&FILE_ATTRIBUTE_REPARSE_POINT))return;
    if(!fc_output_path(name,file) || !CreateDirectoryW(file,NULL))return;
    strcpy(session_logs,name); /* F8 remains available even when the log fails. */
    strcat(name,"/" SESSION_FILE);
    if(!fc_output_path(name,file))return;
    /* A failed freopen closes the old stream. Open first so a read-only
       log cannot prevent startup or invalidate an inherited stderr. */
    FILE *log=_wfopen(file,L"wb");
    if(!log)return;
    int fd=_fileno(stderr);
    if(fd<0 && _wfreopen(L"NUL",L"wb",stderr)){
        /* GUI launches without a console need a new stream. Reopening
           resets the startup buffering choice, hiding pause and seek
           diagnostics until a full block is written or the viewer exits. */
        setbuf(stderr,NULL);
        fd=_fileno(stderr);
    }
    if(fd>=0 && !_dup2(_fileno(log),fd))_setmode(fd,_O_BINARY);
    fclose(log);
}
#else
void fc_process_snapshot(void) {
    struct rusage stats;
    if(getrusage(RUSAGE_SELF,&stats))return;
#ifdef __APPLE__
    stats.ru_maxrss/=1024;
#endif
    fprintf(stderr,"max_rss_kib=%ld\n",stats.ru_maxrss);
}
static int logging_to_file;
static int startup_error(int probe,const char *detail,const char *advice){
    fprintf(stderr,"startup failed %s %s\n",detail,advice);
    if(logging_to_file)fprintf(stdout,"%s %s\n",detail,advice);
    return 0;
}
/* Keep stderr intact until a fresh log is open. Use the same UTC names
   as Windows so reports and recordings can be matched on any host. */
static int open_session_log(void){
    struct timespec now;
    struct tm utc;
    if(clock_gettime(CLOCK_REALTIME,&now) || !gmtime_r(&now.tv_sec,&utc))return 0;
    char name[96];
    snprintf(name,sizeof name,SESSION_ID,utc.tm_year+1900,utc.tm_mon+1,utc.tm_mday,
             utc.tm_hour,utc.tm_min,utc.tm_sec,(int)(now.tv_nsec/1000000),(unsigned long)getpid());
    if(mkdir(LOG_ROOT,0700) && errno!=EEXIST)return 0;
    const int flags=O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC;
    int root=open(LOG_ROOT,flags);
    if(root<0)return 0;
    int dir=mkdirat(root,name,0700) ? -1 : openat(root,name,flags);
    close(root);
    if(dir<0)return 0;
    snprintf(session_logs,sizeof session_logs,LOG_ROOT "/%s",name);
    int fd=openat(dir,SESSION_FILE,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    close(dir);
    if(fd<0)return 0;
    if(fd!=STDERR_FILENO){
        int redirected=dup2(fd,STDERR_FILENO);
        close(fd);
        if(redirected<0)return 0;
    }
    clearerr(stderr);
    return 1;
}
#endif

int desktop_init(int probe,char identity[65]) {
#ifdef _WIN32
    WCHAR module[4096];
    DWORD length=GetModuleFileNameW(NULL,module,_countof(module));
    if(!length || length>=_countof(module) || !game_directory(module))
        return startup_error(probe,"Cannot open the game folder.",
            "Move the entire folder to a short writable path such as C:\\Games\\OpenFC.");
    if(!probe)open_session_log();
    /* A player can name the engine freely. Logs and recordings must both
       identify the running module, even with another build beside it. */
    if(!hash_and_close(_wfopen(module,L"rb"),identity))
        return startup_error(probe,"Cannot read the running engine executable.",
            "Check read access to the engine file and try again.");
#else
#ifdef __APPLE__
    setlocale(LC_CTYPE,"UTF-8");
#else
    setlocale(LC_CTYPE,"");
#endif
    char module[PATH_MAX],dir[PATH_MAX];
    if(!winport_exe_path(module,sizeof module) || !hash_and_close(fopen(module,"rb"),identity))
        return startup_error(probe,"Cannot read engine binary.",strerror(errno));
    strcpy(dir,module);
    char *end=strrchr(dir,'/');
    if(!end)return 0;
    end[1]=0;
    const char *override=getenv("FC_GAME_DIR");
    if(chdir(override && *override?override:dir))
        return startup_error(probe,"Cannot open game directory.",strerror(errno));
    const char *cwd=getcwd(dir,sizeof dir);
    if(cwd && override && *override)setenv("FC_GAME_DIR",cwd,1);
    if(!probe){
        logging_to_file=open_session_log();
        if(logging_to_file){
            printf("OpenFCEngine log: %s%s%s/" SESSION_FILE "\n",cwd?cwd:"",cwd?"/":"",session_logs);
            fflush(stdout);
        }else{
            fprintf(stderr,"Cannot open a session log under " LOG_ROOT ". Continuing on stderr.\n");
        }
    }
#endif
    fprintf(stderr,"engine sha256=%s\n",identity);
    fprintf(stderr,"window title=%s\n",FC_PC_APP_BUILD_TITLE);
#ifndef _WIN32
    if(probe && cwd)fprintf(stderr,"game directory=%s\n",cwd);
#endif
    /* Checksum differences inside missions/ identify mods for comparison.
       Shared resources are required at boot. Individual maps and loading
       pictures can be absent. Read only the nine menu sounds from the EXE. */
#ifdef _WIN32
    DWORD began=GetTickCount();
#else
    Uint32 began=SDL_GetTicks();
#endif
    const char *advice=read_installed_data("FCopLAPD.exe");
    if(advice)return startup_error(probe,"Cannot read original FCopLAPD.exe data.",advice);
    unsigned files=0,custom=0,missing=0;
    for(unsigned i=0;i<sizeof stock_files/sizeof *stock_files;i++) {
        const char *file=stock_files[i].path;
        int mission=!strncmp(file,"missions/",9);
        int optional=mission &&
                     (fc_archive_name(file+9) || !strncmp(file+9,"Ld",2) || !strcmp(file+9,"Load.BMP"));
        char path[MAX_PATH],actual[65]="unknown";
        int found=data_path(file,path);
        int hashed=found==1 && hash_and_close(fopen(path,"rb"),actual);
        if(optional && found>=0 && !hashed){
            fprintf(stderr,"mission file=%s status=unavailable\n",file);
            missing++;
            continue;
        }
        int original=hashed && !strcmp(stock_files[i].sha,actual);
        int ok=original || (mission && hashed);
        fprintf(stderr,"identity file=%s sha256=%s ok=%d\n",file,actual,ok);
        if(!ok){
            char detail[160];
            snprintf(detail,sizeof detail,"%s: %s",
                     mission?"Missing, unreadable or ambiguous file":"Missing, unreadable or mismatched file",file);
            return startup_error(probe,detail,"Check the PC files and remove duplicate names that differ only in case.");
        }
        if(!original){
            fprintf(stderr,"mission file=%s status=custom\n",file);
            custom++;
        }
        files++;
    }
#ifdef _WIN32
    unsigned long elapsed=GetTickCount()-began;
#else
    unsigned long elapsed=(Uint32)SDL_GetTicks()-began;
#endif
    if(custom || missing)
        fprintf(stderr,"data catalogued files=%u custom=%u unavailable=%u elapsed_ms=%lu\n",
                files,custom,missing,elapsed);
    else fprintf(stderr,"data verified files=%u elapsed_ms=%lu\n",files,elapsed);
    return 1;
}
