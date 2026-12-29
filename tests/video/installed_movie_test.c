#include "platform/game_files.h"
#include "ui/install_settings.h"
#include <assert.h>
#include <string.h>

int real_installed_movie(const char *name,char *resolved,size_t capacity);

static unsigned attempts,found;
static const char *wanted;
int fc_game_movie_path(const char *path,char *resolved,size_t capacity) {
    char expected[FC_GAME_PATH_CAPACITY];
    assert(attempts<2);
    assert(fc_install_path(expected,sizeof expected,
                           attempts?FC_PATH_MEDIA_VIDEO:FC_PATH_MOVIES,wanted));
    assert(!strcmp(path,expected));
    if (++attempts!=found || strlen(expected)>=capacity) return 0;
    strcpy(resolved,expected);
    return 1;
}

int main(void) {
    const char *names[]={"ea_logo.mpg","intro.mpg","credits.mpg",
                         "cwrules.mpg","multibrf.mpg"};
    char path[FC_GAME_PATH_CAPACITY];
    for (unsigned i=0;i<sizeof names/sizeof *names;i++) {
        wanted=names[i];
        for (found=0;found<3;found++) {
            attempts=0;
            assert(real_installed_movie(wanted,path,sizeof path)==(found!=0));
            assert(attempts==(found==1?1u:2u));
            if (found) assert(strstr(path,wanted));
        }
    }
    attempts=0;
    memset(path,'x',sizeof path);
    path[sizeof path-1]=0;
    assert(!real_installed_movie(NULL,path,sizeof path));
    assert(!real_installed_movie("",path,sizeof path));
    assert(!real_installed_movie(path,path,sizeof path));
    assert(!attempts);
    return 0;
}
