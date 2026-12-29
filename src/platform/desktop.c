/* Locate the game installation, logs and player executable. */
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
#include <stdlib.h>
#include <string.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/app_title.h"
#include "desktop_paths.h"

/* Standard error may have been redirected, even in a GUI-only launch. */
void fc_write_log(const uint8_t *line,size_t length){
    (void)fwrite(line,1,length,stderr);
}

#ifndef _WIN32
int fc_executable_path(char *dest,size_t capacity) {
#ifdef __APPLE__
    char executable[PATH_MAX];
    uint32_t length=sizeof executable;
    if (_NSGetExecutablePath(executable,&length)) return 0;
#else
    const char *executable="/proc/self/exe";
#endif
    char *resolved=realpath(executable,NULL);
    if (!resolved) return 0;
    size_t bytes=strlen(resolved)+1;
    if (bytes<=capacity) memcpy(dest,resolved,bytes);
    free(resolved);
    return bytes<=capacity;
}
#endif

#define LOG_ROOT "OpenFCEngine-logs"
#define SESSION_FILE "session.log"
#define SESSION_ID "pc-%04d%02d%02d-%02d%02d%02d-%03d-%lu"

static char session_logs[MAX_PATH];
const char *fc_session_logs(void){return session_logs[0]?session_logs:NULL;}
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
int fc_sample_digest(unsigned char *bytes,unsigned size,char actual[65]) {
    return data_digest(NULL,bytes,size,actual);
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
/* Read and measure the same file, even if its name changes mid-probe. */
int fc_mission_header(const char *path,uint8_t header[24],int64_t *size){
    FILE *f=fopen(path,"rb");
    if(!f)return 0;
    if(fread(header,1,24,f)!=24)header[0]=0;
#ifdef _WIN32
    *size=_filelengthi64(_fileno(f));
#else
    struct stat status;
    *size=fstat(fileno(f),&status)?-1:status.st_size;
#endif
    fclose(f);
    return 1;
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
void fc_startup_notice(int probe,const char *detail,const char *advice){
    char msg[512];
    snprintf(msg,sizeof msg,"%s\n\n%s",detail,advice);
    fprintf(stderr,"startup failed %s %s\n",detail,advice);
    if(!probe) MessageBoxA(NULL,msg,FC_PC_APP_BUILD_TITLE,MB_OK|MB_ICONERROR);
}
static int game_directory(const WCHAR *module) {
    WCHAR path[4096],alias[4096];
    const WCHAR *end=wcsrchr(module,L'\\');
    if(!end) return 0;
    size_t len=(size_t)(end-module)+1;
    if(len>=_countof(path)) return 0;
    memcpy(path,module,len*sizeof *path);
    path[len]=0;
    /* The file reader uses narrow paths. Prefer a short alias when the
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
void fc_startup_notice(int probe,const char *detail,const char *advice){
    (void)probe;
    if(!advice)advice=strerror(errno);
    fprintf(stderr,"startup failed %s %s\n",detail,advice);
    if(logging_to_file)fprintf(stdout,"%s %s\n",detail,advice);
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

/* Enter the native installation and bind stderr. A directory failure
   returns -1, an unreadable executable 0. POSIX preserves errno for
   the immediate startup notice. A blocked log is always nonfatal. */
int fc_open_desktop(int probe,char identity[65]) {
#ifdef _WIN32
    WCHAR module[4096];
    DWORD length=GetModuleFileNameW(NULL,module,_countof(module));
    if(!length || length>=_countof(module) || !game_directory(module))
        return -1;
    if(!probe)open_session_log();
    /* A player can name the engine freely. Logs and recordings must both
       identify the running module, even with another build beside it. */
    if(!hash_and_close(_wfopen(module,L"rb"),identity))
        return 0;
#else
#ifdef __APPLE__
    setlocale(LC_CTYPE,"UTF-8");
#else
    setlocale(LC_CTYPE,"");
#endif
    char module[PATH_MAX],dir[PATH_MAX];
    if(!fc_executable_path(module,sizeof module) || !hash_and_close(fopen(module,"rb"),identity))
        return 0;
    strcpy(dir,module);
    char *end=strrchr(dir,'/');
    if(!end){errno=ENOENT;return -1;}
    end[1]=0;
    const char *override=getenv("FC_GAME_DIR");
    if(chdir(override && *override?override:dir))
        return -1;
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
    return 1;
}
