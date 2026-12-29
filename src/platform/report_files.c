/* Native report paths, SDL's platform-specific thread entry and exclusive
   publication. The worker has a private directory. Only a complete report
   can be renamed into place. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "win_output.h"
typedef wchar_t PathChar;
#else
#include <limits.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#define MAX_PATH PATH_MAX
#define FC_OUTPUT_CAP PATH_MAX
typedef char PathChar;
#endif
int fc_report_digest(const PathChar *file,char hex[65]);

/* Probe directories are supplied by the lab. Only engine-generated names
   are eligible for the extended game-directory path. */
static int report_path(const char *dir,int probe,const char *suffix,PathChar path[FC_OUTPUT_CAP]){
    char relative[MAX_PATH];
    int n=snprintf(relative,sizeof relative,"%s%s",dir,suffix);
    if(n<1 || (size_t)n>=sizeof relative)return 0;
#ifdef _WIN32
    if(probe)return MultiByteToWideChar(CP_ACP,0,relative,-1,path,FC_OUTPUT_CAP)>0;
    return fc_output_path(relative,path);
#else
    (void)probe;
    strcpy(path,relative);
    return 1;
#endif
}

int fc_report_folder(const char *dir,int probe){
    PathChar file[FC_OUTPUT_CAP];
    if(!report_path(dir,probe,"/report.json.tmp",file) || !report_path(dir,probe,"",file))return 0;
#ifdef _WIN32
    return CreateDirectoryW(file,NULL)!=0;
#else
    return !mkdir(file,0700);
#endif
}

int fc_report_bitmap(const char *dir,int probe,SDL_Surface *rgb,char sha[65]){
    PathChar file[FC_OUTPUT_CAP];
    if(!report_path(dir,probe,"/frame.bmp",file))return 0;
#ifdef _WIN32
    char utf8[3*FC_OUTPUT_CAP];
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,file,-1,utf8,sizeof utf8,NULL,NULL))return 0;
    const char *path=utf8;
#else
    const char *path=file;
#endif
    return SDL_SaveBMP(rgb,path) && fc_report_digest(file,sha);
}

int fc_report_publish(const char *dir,int probe,const unsigned char *bytes,size_t size){
    PathChar file[FC_OUTPUT_CAP],staging[FC_OUTPUT_CAP];
    if(!report_path(dir,probe,"/report.json.tmp",staging))return 0;
#ifdef _WIN32
    FILE *f=_wfopen(staging,L"wb");
#else
    FILE *f=fopen(staging,"wbx");
#endif
    if(!f)return 0;
    int ok=fwrite(bytes,1,size,f)==size && !ferror(f);
    if(fclose(f) || !ok || !report_path(dir,probe,"/report.json",file))return 0;
#ifdef _WIN32
    return MoveFileW(staging,file)!=0;
#elif defined(__APPLE__)
    return !renamex_np(staging,file,RENAME_EXCL);
#else
    return !renameat2(AT_FDCWD,staging,AT_FDCWD,file,RENAME_NOREPLACE);
#endif
}
