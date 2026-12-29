/* Native transport for one replay child. The session format, cancellation,
   input pump and ownership between visits live in replay_ffi/viewer. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <crt_externs.h>
#endif
#include "platform/desktop_paths.h"
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
static HANDLE owner;

void *fc_review_create(size_t bytes,uintptr_t *out,uint32_t *id){
    SECURITY_ATTRIBUTES security={sizeof security,NULL,TRUE};
    HANDLE channel=CreateFileMappingW(INVALID_HANDLE_VALUE,&security,PAGE_READWRITE,0,(DWORD)bytes,NULL);
    if(!channel)return NULL;
    void *view=MapViewOfFile(channel,FILE_MAP_WRITE,0,0,bytes);
    if(!view){CloseHandle(channel);return NULL;}
    *id=GetCurrentProcessId();
    *out=(uintptr_t)channel;
    return view;
}
void fc_review_unmap(void *view,size_t bytes){(void)bytes;UnmapViewOfFile(view);}
void fc_review_close(uintptr_t channel){CloseHandle((HANDLE)channel);}
int fc_review_attach(uint32_t id){
    if(id==GetCurrentProcessId())return 0;
    owner=OpenProcess(SYNCHRONIZE,FALSE,id);
    return owner!=NULL;
}
void fc_review_detach(void){CloseHandle(owner);owner=NULL;}
int fc_review_gone(uint32_t id){(void)id;return WaitForSingleObject(owner,0)!=WAIT_TIMEOUT;}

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
uintptr_t fc_review_start(uintptr_t channel,uint32_t *id){
    PROCESS_INFORMATION process={0};
    if(!start_child((HANDLE)channel,&process)){*id=GetLastError();return 0;}
    CloseHandle(process.hThread);
    *id=process.dwProcessId;
    return (uintptr_t)process.hProcess;
}
/* Zero asks the main thread to pump input. Only a confirmed exit gives
   the parent permission to collect a child's edits from shared memory. */
int fc_review_wait_child(uintptr_t token,uint32_t *code){
    HANDLE process=(HANDLE)token;
    if(WaitForSingleObject(process,20)==WAIT_TIMEOUT)return 0;
    DWORD result=0;
    int ended=GetExitCodeProcess(process,&result) && result!=STILL_ACTIVE;
    *code=result;
    CloseHandle(process);
    return ended?1:-1;
}

void *fc_review_receive(const char *token,size_t bytes){
    if(!token || !*token || strlen(token)>16 || strspn(token,"0123456789abcdef")!=strlen(token))return NULL;
    HANDLE channel=(HANDLE)(uintptr_t)strtoull(token,NULL,16);
    void *view=MapViewOfFile(channel,FILE_MAP_WRITE,0,0,bytes);
    if(view)CloseHandle(channel);
    return view;
}
#else
/* The child receives an unlinked file as descriptor 3. Duplication
   from above 3 also clears close-on-exec on the child's copy. */
void *fc_review_create(size_t bytes,uintptr_t *out,uint32_t *id){
    FILE *tmp=tmpfile();
    if(!tmp)return NULL;
    int channel=fcntl(fileno(tmp),F_DUPFD_CLOEXEC,4);
    fclose(tmp);
    if(channel<0)return NULL;
    void *view=MAP_FAILED;
    if(!ftruncate(channel,(off_t)bytes))
        view=mmap(NULL,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,channel,0);
    if(view==MAP_FAILED){close(channel);return NULL;}
    *id=(uint32_t)getpid();
    *out=(uintptr_t)channel;
    return view;
}
void fc_review_unmap(void *view,size_t bytes){munmap(view,bytes);}
void fc_review_close(uintptr_t channel){close((int)channel);}
int fc_review_attach(uint32_t id){return (uint32_t)getppid()==id;}
void fc_review_detach(void){}
int fc_review_gone(uint32_t id){return (uint32_t)getppid()!=id;}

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
uintptr_t fc_review_start(uintptr_t channel,uint32_t *id){
    pid_t pid;
    if(!start_child((int)channel,&pid))return 0;
    *id=(uint32_t)pid;
    return (uintptr_t)pid;
}
int fc_review_wait_child(uintptr_t token,uint32_t *code){
    int status;
    pid_t n=waitpid((pid_t)token,&status,WNOHANG);
    if(n<0 && errno!=EINTR)return -1;
    if(n<=0)return 0;
    *code=WIFEXITED(status)?(uint32_t)WEXITSTATUS(status):UINT32_MAX;
    return 1;
}
void *fc_review_receive(const char *token,size_t bytes){
    if(!token || strcmp(token,"3"))return NULL;
    struct stat st;
    if(fstat(3,&st) || !S_ISREG(st.st_mode) || st.st_nlink!=0 ||
       st.st_size!=(off_t)bytes || st.st_uid!=getuid())return NULL;
    void *view=mmap(NULL,bytes,PROT_READ|PROT_WRITE,MAP_SHARED,3,0);
    close(3);
    return view==MAP_FAILED?NULL:view;
}
#endif
