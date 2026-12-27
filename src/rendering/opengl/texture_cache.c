/* Disposable, local colour pages. No game paths, texture names,
   player options or dynamic lighting data are stored here. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <bcrypt.h>
#include <stdio.h>
#include "platform/win_output.h"
#else
#include <limits.h>
#include <errno.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include "platform/posix_digest.h"
#endif
#include <string.h>
#include "texture_cache.h"
#include "texture_scale.h"

/* A 2x square occupies one block and a 4x square four consecutive blocks.
   Grow on demand, then wrap. Ignore the disk index for allocation sizes.
   One writer owns the file. Other sessions can always enlarge normally. */
enum { BLOCK_BYTES=FC_PAGE_PIXELS*4*2, BLOCK_COUNT=640, DIGEST_SIZE=32 };
typedef struct {
    uint8_t input[DIGEST_SIZE];
    uint64_t checksum[2];
    uint32_t blocks,reserved;
} PageRecord;
typedef struct {
    char format[16],binary[64];
    uint32_t next,reserved;
    PageRecord entries[BLOCK_COUNT];
} PageIndex;
_Static_assert(sizeof(PageRecord)==56 && sizeof(PageIndex)==88+56*BLOCK_COUNT,"cache index layout");
static const char format[16]="OpenFC-HD-art-2";
static struct {
#ifdef _WIN32
    HANDLE file;
    BCRYPT_ALG_HANDLE algorithm;
#else
    int fd;
#endif
    char binary[65];
    PageIndex index;
    unsigned hits,generated,stored,rejected;
    int unavailable;
#ifdef _WIN32
} cache;

static void close_store(void){
    if(cache.file)CloseHandle(cache.file);
    if(cache.algorithm)BCryptCloseAlgorithmProvider(cache.algorithm,0);
    cache.file=NULL;
    cache.algorithm=NULL;
}
#else
} cache={.fd=-1};
static void close_store(void){
    if(cache.fd>=0)close(cache.fd);
    cache.fd=-1;
}
#endif

void fc_texture_cache_end(void){
    if(cache.hits || cache.generated)
        fprintf(stderr,"texture cache hits=%u generated=%u stored=%u rejected=%u unavailable=%d\n",
                cache.hits,cache.generated,cache.stored,cache.rejected,cache.unavailable);
    close_store();
#ifdef _WIN32
    memset(&cache,0,sizeof cache);
#else
    cache=(typeof(cache)){.fd=-1};
#endif
}

void fc_texture_cache_begin(const char *binary){
    fc_texture_cache_end();
    if(binary && strlen(binary)==64 && strspn(binary,"0123456789abcdef")==64)
        memcpy(cache.binary,binary,64);
}

#ifdef _WIN32
static int position(unsigned offset){
    LARGE_INTEGER to;
    to.QuadPart=offset;
    return SetFilePointerEx(cache.file,to,NULL,FILE_BEGIN);
}

static int read_at(unsigned offset,void *data,DWORD size){
    DWORD got=0;
    return position(offset) && ReadFile(cache.file,data,size,&got,NULL) && got==size;
}

static int write_at(unsigned offset,const void *data,DWORD size){
    DWORD wrote=0;
    return position(offset) && WriteFile(cache.file,data,size,&wrote,NULL) && wrote==size;
}

static int open_store(void){
    wchar_t local[MAX_PATH],dir[FC_OUTPUT_CAP],path[FC_OUTPUT_CAP];
    if(SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,SHGFP_TYPE_CURRENT,local)!=S_OK ||
       !fc_output_join(local,"OpenFCEngine",dir) ||
       !fc_output_join(local,"OpenFCEngine/WorldTextures.cache",path))return 0;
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
    cache.file=f;
    BY_HANDLE_FILE_INFORMATION info;
    if(!GetFileInformationByHandle(f,&info) || info.nNumberOfLinks!=1 ||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) ||
       GetFileType(f)!=FILE_TYPE_DISK)return 0;
    if(existing){
        char tag[sizeof format];
        if(!read_at(0,tag,sizeof tag) || memcmp(tag,format,sizeof tag))return 0;
        if(!info.nFileSizeHigh && info.nFileSizeLow<=sizeof cache.index+BLOCK_COUNT*BLOCK_BYTES &&
           read_at(0,&cache.index,sizeof cache.index) &&
           !memcmp(cache.index.binary,cache.binary,sizeof cache.index.binary) &&
           cache.index.next<=BLOCK_COUNT)return 1;
    }
    memset(&cache.index,0,sizeof cache.index);
    memcpy(cache.index.format,format,sizeof format);
    memcpy(cache.index.binary,cache.binary,sizeof cache.index.binary);
    return write_at(0,&cache.index,sizeof cache.index) && SetEndOfFile(f);
}

static int start_store(void){
    if(cache.file)return 1;
    return !BCryptOpenAlgorithmProvider(&cache.algorithm,BCRYPT_SHA256_ALGORITHM,NULL,0) && open_store();
}
#else
static int read_at(unsigned offset,void *data,unsigned size){
    return pread(cache.fd,data,size,offset)==size;
}
static int write_at(unsigned offset,const void *data,unsigned size){
    return pwrite(cache.fd,data,size,offset)==size;
}
static int start_store(void){
    if(cache.fd>=0)return 1;
    const char *home=getenv("HOME");
#ifdef __APPLE__
    const char *suffix="/Library/Caches/OpenFCEngine";
#else
    const char *suffix="/.cache/OpenFCEngine";
    const char *xdg=getenv("XDG_CACHE_HOME");
    if(xdg && xdg[0]=='/'){
        home=xdg;
        suffix="/OpenFCEngine";
    }
#endif
    if(!home || home[0]!='/')return 0;
    char path[PATH_MAX];
    int written=snprintf(path,sizeof path,"%s%s",home,suffix);
    if(written<1 || written>=(int)sizeof path)return 0;
    if(mkdir(path,0700) && errno!=EEXIST)return 0;
    int dir=open(path,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if(dir<0)return 0;
    const char *name="WorldTextures.cache";
    int flags=O_RDWR|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK;
    int fd=openat(dir,name,flags|O_CREAT|O_EXCL,0600);
    int existing=fd<0 && errno==EEXIST;
    if(existing)fd=openat(dir,name,flags);
    close(dir);
    if(fd<0)return 0;
    cache.fd=fd;
    struct stat st;
    if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_uid!=getuid() ||
       st.st_nlink!=1 || flock(fd,LOCK_EX|LOCK_NB))return 0;
    if(existing){
        char tag[sizeof format];
        if(!read_at(0,tag,sizeof tag) || memcmp(tag,format,sizeof tag))return 0;
        if(st.st_size<=sizeof cache.index+BLOCK_COUNT*BLOCK_BYTES &&
           read_at(0,&cache.index,sizeof cache.index) &&
           !memcmp(cache.index.binary,cache.binary,sizeof cache.index.binary) &&
           cache.index.next<=BLOCK_COUNT)return 1;
    }
    memset(&cache.index,0,sizeof cache.index);
    memcpy(cache.index.format,format,sizeof format);
    memcpy(cache.index.binary,cache.binary,sizeof cache.index.binary);
    return write_at(0,&cache.index,sizeof cache.index) && !ftruncate(fd,sizeof cache.index);
}
#endif

static void disable_store(void){
    close_store();
    cache.unavailable=1;
}

typedef struct {
    const void *data;
    unsigned size;
} Piece;

static int digest(uint8_t out[DIGEST_SIZE],const Piece *pieces,unsigned count){
#ifdef _WIN32
    BCRYPT_HASH_HANDLE hash=NULL;
    if(BCryptCreateHash(cache.algorithm,&hash,NULL,0,NULL,0,0))return 0;
    int ok=1;
    for(unsigned i=0;i<count && ok;i++)
        ok=!BCryptHashData(hash,(PUCHAR)pieces[i].data,pieces[i].size,0);
    if(ok)ok=!BCryptFinishHash(hash,out,DIGEST_SIZE,0);
    BCryptDestroyHash(hash);
    return ok;
#else
    fc_digest hash;
    if(!fc_digest_begin(&hash))return 0;
    int ok=1;
    for(unsigned i=0;ok && i<count;i++)
        ok=fc_digest_write(&hash,pieces[i].data,pieces[i].size);
    return fc_digest_finish(&hash,out) && ok;
#endif
}

static unsigned offset(unsigned block){
    return sizeof cache.index+block*BLOCK_BYTES;
}

/* SHA-256 identifies the inputs. The derived square is just raw colours.
   Check for interrupted writes and disk corruption with the renderer's
   multiply and xor fingerprint, in two independent lanes of pixel words. */
static void checksum(uint64_t out[2],const uint8_t *key,const uint16_t *pixels,unsigned blocks){
    uint64_t pair[2];
    memcpy(pair,key,sizeof pair);
    for(unsigned i=0;i<blocks*(BLOCK_BYTES/2);i+=2){
        pair[0]=(pair[0]^pixels[i])*UINT64_C(1099511628211);
        pair[1]=(pair[1]^pixels[i+1])*UINT64_C(1099511628211);
    }
    memcpy(out,pair,sizeof pair);
}

static int find_page(const uint8_t *key,uint16_t *pixels,unsigned blocks){
    for(unsigned i=0;i<=BLOCK_COUNT-blocks;i++){
        PageRecord *r=&cache.index.entries[i];
        if(r->reserved || r->blocks!=blocks || memcmp(r->input,key,DIGEST_SIZE))continue;
        if(read_at(offset(i),pixels,blocks*BLOCK_BYTES)){
            uint64_t actual[2];
            checksum(actual,key,pixels,blocks);
            if(!memcmp(r->checksum,actual,sizeof actual))return 1;
        }
        r->blocks=0;
        cache.rejected++;
    }
    return 0;
}

static int store_page(const uint8_t *key,const uint16_t *pixels,unsigned blocks){
    PageIndex *index=&cache.index;
    unsigned start=index->next<=BLOCK_COUNT-blocks?index->next:0;
    PageRecord updated={.blocks=blocks};
    memcpy(updated.input,key,DIGEST_SIZE);
    checksum(updated.checksum,key,pixels,blocks);
    if(!write_at(offset(start),pixels,blocks*BLOCK_BYTES))return 0;
    /* Invalidate every earlier entry that overlaps the new square. */
    for(unsigned i=0;i<start+blocks;i++){
        PageRecord *r=&index->entries[i];
        if(r->blocks>BLOCK_COUNT-i || i+r->blocks>start)r->blocks=0;
    }
    index->entries[start]=updated;
    index->next=start+blocks;
    return write_at(0,index,sizeof *index);
}

int fc_texture_cache_enlarge(uint16_t *dst,const uint16_t *source,
                             const uint8_t *indices,const uint8_t *neutral,int mode){
    unsigned scale=fc_texture_scale(mode);
    if(scale<2)return 0;
    unsigned blocks=scale*scale/4;
    uint8_t key[DIGEST_SIZE];
    if(cache.binary[0] && !cache.unavailable){
        /* The same PC colours can use different transparency or coverage
           indices in a custom map. All three inputs affect the result. */
        const Piece inputs[]={{cache.binary,64},{&mode,sizeof mode},{source,FC_PAGE_PIXELS*2},
                              {indices,FC_PAGE_PIXELS},{neutral,512}};
        if(!start_store() || !digest(key,inputs,sizeof inputs/sizeof *inputs))disable_store();
        else if(find_page(key,dst,blocks)){cache.hits++;return 1;}
    }
    fc_art_enlarge(dst,source,indices,neutral,mode);
    if(cache.binary[0]){
        cache.generated++;
        if(!cache.unavailable){
            if(store_page(key,dst,blocks))cache.stored++;
            else disable_store();
        }
    }
    return 0;
}
