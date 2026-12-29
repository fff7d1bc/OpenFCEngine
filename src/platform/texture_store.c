/* The renderer owns each cache session. These adapters validate and
   lock its native file and feed its borrowed byte ranges to the OS. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <bcrypt.h>
#include "platform/win_output.h"
#else
#include <limits.h>
#include <errno.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include "platform/posix_digest.h"
#endif
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

enum { DIGEST_SIZE=32 };
typedef struct {
#ifdef _WIN32
    HANDLE file;
    BCRYPT_ALG_HANDLE algorithm;
#else
    int fd;
#endif
} Store;

void fc_texture_store_close(Store *cache){
#ifdef _WIN32
    if(cache->file)CloseHandle(cache->file);
    if(cache->algorithm)BCryptCloseAlgorithmProvider(cache->algorithm,0);
    cache->file=NULL;
    cache->algorithm=NULL;
#else
    if(cache->fd>=0)close(cache->fd);
    cache->fd=-1;
#endif
}

#ifdef _WIN32
static int position(const Store *cache,unsigned offset){
    LARGE_INTEGER to;
    to.QuadPart=offset;
    return SetFilePointerEx(cache->file,to,NULL,FILE_BEGIN);
}

static int read_at(const Store *cache,unsigned offset,void *data,DWORD size){
    DWORD got=0;
    return position(cache,offset) && ReadFile(cache->file,data,size,&got,NULL) && got==size;
}

static int write_at(const Store *cache,unsigned offset,const void *data,DWORD size){
    DWORD wrote=0;
    return position(cache,offset) && WriteFile(cache->file,data,size,&wrote,NULL) && wrote==size;
}

int fc_texture_store_open(Store *cache,uint64_t *size,const char *folder,const char *name){
    char relative[MAX_PATH];
    int n=snprintf(relative,sizeof relative,"%s/%s",folder,name);
    if(n<=0 || n>=(int)sizeof relative)return 0;
    if(BCryptOpenAlgorithmProvider(&cache->algorithm,BCRYPT_SHA256_ALGORITHM,NULL,0))return 0;
    wchar_t local[MAX_PATH],dir[FC_OUTPUT_CAP],path[FC_OUTPUT_CAP];
    if(SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,SHGFP_TYPE_CURRENT,local)!=S_OK ||
       !fc_output_join(local,folder,dir) ||
       !fc_output_join(local,relative,path))return 0;
    if(!CreateDirectoryW(dir,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS)return 0;
    DWORD attrs=GetFileAttributesW(dir);
    if(attrs==INVALID_FILE_ATTRIBUTES || !(attrs&FILE_ATTRIBUTE_DIRECTORY) ||
       (attrs&FILE_ATTRIBUTE_REPARSE_POINT))return 0;

    /* Never truncate by name. Check ownership and the opened object first.
       A foreign file at this path, even an empty one, stays untouched. */
    DWORD flags=FILE_FLAG_OPEN_REPARSE_POINT|FILE_ATTRIBUTE_NOT_CONTENT_INDEXED;
    HANDLE f=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_ALWAYS,flags,NULL);
    if(f==INVALID_HANDLE_VALUE)return 0;
    int existing=GetLastError()==ERROR_ALREADY_EXISTS;
    cache->file=f;
    BY_HANDLE_FILE_INFORMATION info;
    if(!GetFileInformationByHandle(f,&info) || info.nNumberOfLinks!=1 ||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) ||
       GetFileType(f)!=FILE_TYPE_DISK)return 0;
    *size=((uint64_t)info.nFileSizeHigh<<32)|info.nFileSizeLow;
    return existing?2:1;
}

int fc_texture_store_write(const Store *cache,unsigned offset,const void *data,unsigned size,int truncate){
    return write_at(cache,offset,data,size) && (!truncate || SetEndOfFile(cache->file));
}
#else
static int read_at(const Store *cache,unsigned offset,void *data,unsigned size){
    return pread(cache->fd,data,size,offset)==size;
}
static int write_at(const Store *cache,unsigned offset,const void *data,unsigned size){
    return pwrite(cache->fd,data,size,offset)==size;
}
int fc_texture_store_open(Store *cache,uint64_t *size,const char *folder,const char *name){
    const char *home=getenv("HOME");
#ifdef __APPLE__
    const char *suffix="/Library/Caches/";
#else
    const char *suffix="/.cache/";
    const char *xdg=getenv("XDG_CACHE_HOME");
    if(xdg && xdg[0]=='/'){
        home=xdg;
        suffix="/";
    }
#endif
    if(!home || home[0]!='/')return 0;
    char path[PATH_MAX];
    int written=snprintf(path,sizeof path,"%s%s%s",home,suffix,folder);
    if(written<1 || written>=(int)sizeof path)return 0;
    if(mkdir(path,0700) && errno!=EEXIST)return 0;
    int dir=open(path,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if(dir<0)return 0;
    int flags=O_RDWR|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK;
    int fd=openat(dir,name,flags|O_CREAT|O_EXCL,0600);
    int existing=fd<0 && errno==EEXIST;
    if(existing)fd=openat(dir,name,flags);
    close(dir);
    if(fd<0)return 0;
    cache->fd=fd;
    struct stat st;
    if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_uid!=getuid() ||
       st.st_nlink!=1 || flock(fd,LOCK_EX|LOCK_NB))return 0;
    *size=(uint64_t)st.st_size;
    return existing?2:1;
}
int fc_texture_store_write(const Store *cache,unsigned offset,const void *data,unsigned size,int truncate){
    return write_at(cache,offset,data,size) && (!truncate || !ftruncate(cache->fd,(off_t)offset+size));
}
#endif

int fc_texture_store_read(const Store *cache,unsigned offset,void *data,unsigned size){
    return read_at(cache,offset,data,size);
}

typedef struct {
    const void *data;
    unsigned size;
} Piece;

int fc_texture_store_digest(const Store *cache,uint8_t out[DIGEST_SIZE],const Piece *pieces,unsigned count){
#ifdef _WIN32
    BCRYPT_HASH_HANDLE hash=NULL;
    if(BCryptCreateHash(cache->algorithm,&hash,NULL,0,NULL,0,0))return 0;
    int ok=1;
    for(unsigned i=0;i<count && ok;i++)
        ok=!BCryptHashData(hash,(PUCHAR)pieces[i].data,pieces[i].size,0);
    if(ok)ok=!BCryptFinishHash(hash,out,DIGEST_SIZE,0);
    BCryptDestroyHash(hash);
    return ok;
#else
    (void)cache;
    fc_digest hash;
    if(!fc_digest_begin(&hash))return 0;
    int ok=1;
    for(unsigned i=0;ok && i<count;i++)
        ok=fc_digest_write(&hash,pieces[i].data,pieces[i].size);
    return fc_digest_finish(&hash,out) && ok;
#endif
}
