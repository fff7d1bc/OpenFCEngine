/* Exercise the native read paths in the check runner's disposable folder. */
/* The independent ring test replaces its archive provider. This test
   links the actual platform and archive with the same public signatures. */
#define fc_game_movie_path real_game_movie_path
#define fc_archive_open real_archive_open
#define fc_archive_ready real_archive_ready
#define fc_archive_begin_close real_archive_begin_close
#define fc_archive_close real_archive_close
#include "platform/game_files.h"
#include "reader_check.h"
#include "maps/custom.h"
int fc_game_movie_path(const char *requested,char *path,size_t capacity);
int fc_game_exists(const char *requested);
#include <assert.h>
#include <fcntl.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define make_directory(path) _mkdir(path)
#define change_directory(path) _chdir(path)
#else
#include <sys/stat.h>
#include <unistd.h>
#define make_directory(path) mkdir(path,0700)
#define change_directory(path) chdir(path)
#endif

static const char *last;
static unsigned visits;
static int custom;

void fc_visit_archive(const char *name) {
    assert(fc_game_files_open());
    if (last && !strcmp(last,name)) assert(last==name);
    last=name;
    ++visits;
}
const char *fc_custom_digest(const char *name) {
    return custom && !strcmp(name,"Mp")?"pinned":NULL;
}
int fc_custom_open(void) {
    assert(custom);
    if (custom<0) return -1;
#ifdef _WIN32
    return _open("selected.map",_O_RDONLY|_O_BINARY);
#else
    return open("selected.map",O_RDONLY);
#endif
}
static void put(const char *path,const char *data) {
    FILE *f=fopen(path,"wb");
    assert(f && fwrite(data,1,strlen(data),f)==strlen(data));
    assert(!fclose(f));
}

static void check_paths(void) {
    char path[FC_GAME_PATH_CAPACITY];
    assert(!make_directory("mIssiOns"));
    assert(!make_directory("MovIes"));
    assert(!make_directory("FCopLAPD"));
    assert(!make_directory("FCopLAPD/MiSSions"));
    put("mIssiOns/Mp","stock");
    put("mIssiOns/M1A1","abcdef");
    put("mIssiOns/GlblDaTa","globals");
    put("mIssiOns/LAX2","continuation");
    put("MovIes/RULeS.mpg","video");
    put("FCopLAPD/MiSSions/Mp","disc");
    put("selected.map","custom\n\032\r\n");
    put("ContROLS.TxT","Keyboard: A\r\n");
    assert(fc_game_file_path("C:\\\\MiSSIONS\\mP",path,sizeof path)==1);
    assert(!strcmp(path,"mIssiOns/Mp"));
    size_t size=strlen(path);
    assert(fc_game_file_path("missions/mp",path,size+1)==1);
    assert(!fc_game_file_path("missions/mp",path,size));
    assert(!fc_game_file_path("missions/mp",path,0));
    assert(fc_game_file_path(".\\\\fcoplapd//missions/MP",path,sizeof path)==1);
    assert(!strcmp(path,"FCopLAPD/MiSSions/Mp"));
    assert(fc_game_movie_path("c:/MOVIES\\rules.MPG",path,sizeof path));
    assert(!strcmp(path,"MovIes/RULeS.mpg"));
    assert(!fc_game_movie_path("movies/absent.mpg",path,sizeof path));
    strcpy(path,".\\MiSSIONS/./mP");
    assert(fc_game_file_path(path,path,sizeof path)==1);
    assert(fc_game_exists("controls.txt"));
    assert(!fc_game_exists("D:\\missions\\mp"));
    assert(!fc_game_exists("/missions/mp"));
    assert(!fc_game_exists("missions/../missions/mp"));
    assert(!fc_game_exists("missions/mp/"));
    assert(!fc_game_exists("missions"));
    assert(!fc_game_exists("missions/nope"));
    assert(!fc_game_exists("") && !fc_game_exists(NULL));
    assert(!visits && !fc_game_files_open());
    /* Where the filesystem permits two spellings, insist on an
       unambiguous component even when one matches byte-for-byte. */
    put("mIssiOns/foo","one");
    assert(fc_game_exists("missions/foo"));
    FILE *duplicate=fopen("mIssiOns/FOO","wbx");
    if (duplicate) {
        assert(!fclose(duplicate));
        assert(fc_game_file_path("missions/foo",path,sizeof path)==-1);
        assert(!fc_game_exists("missions/FOO"));
    }
}

static void check_archives(void) {
    unsigned char data[20];
    assert(!fc_archive_ready() && !fc_archive_begin_close());
    assert(!fc_archive_read(0,data,sizeof data));
    assert(fc_archive_open("missions/glbldata")==7);
    assert(!visits && fc_archive_ready() && fc_game_files_open()==1);
    assert(fc_archive_open("C:\\\\MISSIONS\\M1a1")==6);
    assert(visits==1 && !strcmp(last,"M1a1") && fc_game_files_open()==1);
    assert(fc_game_exists("missions/m1A1"));
    assert(visits==2 && fc_game_files_open()==1);
    memset(data,0xa5,sizeof data);
    assert(fc_archive_read(3,data,5)==3 && !memcmp(data,"def",3) && data[3]==0xa5);
    assert(!fc_archive_read(6,data,1));
    assert(fc_archive_read(0,data,2)==2 && !memcmp(data,"ab",2));
    assert(fc_archive_begin_close() && !fc_archive_ready());
    assert(fc_archive_read(1,data,3)==3 && !memcmp(data,"bcd",3));
    fc_archive_close();
    assert(!fc_game_files_open() && !fc_archive_read(0,data,2));
    assert(fc_game_exists("missions/lax2") && !strcmp(last,"Lax2"));
    assert(fc_archive_open("missions/mP")==5 && !strcmp(last,"Mp"));
    assert(fc_archive_read(0,data,sizeof data)==5 && !memcmp(data,"stock",5));
    custom=1;
    assert(fc_archive_open("missions/mp")==10);
    assert(fc_archive_read(0,data,sizeof data)==10 && !memcmp(data,"custom\n\032\r\n",10));
    assert(fc_archive_open(".\\FCopLAPD\\Missions\\Mp")==10);
    assert(fc_archive_read(0,data,6)==6 && !memcmp(data,"custom",6));
    assert(visits==6);
    custom=-1;
    assert(!fc_archive_open("missions/Mp") && !fc_archive_ready());
    assert(!fc_game_exists("FCopLAPD/missions/mp"));
    assert(visits==6 && !fc_game_files_open());
    custom=0;
    assert(fc_archive_open("fcoplapd/missions/mp")==4);
    assert(fc_archive_read(0,data,4)==4 && !memcmp(data,"disc",4));
    fc_archive_close();
    assert(visits==7 && !fc_game_files_open());
}

int main(void) {
    assert(!make_directory("game-files"));
    assert(!change_directory("game-files"));
    check_paths();
    check_archives();
    puts("Game paths, movie probes, archive reads, draining, pinned maps and visit tracking passed");
}
