#include "video/installed_movie.h"
#include "ui/menu_chime.h"
#include <assert.h>
#include <string.h>

static unsigned attempts,found,last,played;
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

int fc_play_menu_sound(unsigned id) {
    last=id;
    ++played;
    return id!=155;
}

int main(void) {
    const char *names[]={"ea_logo.mpg","intro.mpg","credits.mpg",
                         FC_CRIME_RULES_MOVIE,FC_ASSAULT_RULES_MOVIE};
    char path[FC_GAME_PATH_CAPACITY];
    for (unsigned i=0;i<sizeof names/sizeof *names;i++) {
        wanted=names[i];
        for (found=0;found<3;found++) {
            attempts=0;
            assert(fc_installed_movie(wanted,path,sizeof path)==(found!=0));
            assert(attempts==(found==1?1u:2u));
            if (found) assert(strstr(path,wanted));
        }
    }
    attempts=0;
    memset(path,'x',sizeof path);
    path[sizeof path-1]=0;
    assert(!fc_installed_movie(NULL,path,sizeof path));
    assert(!fc_installed_movie("",path,sizeof path));
    assert(!fc_installed_movie(path,path,sizeof path));
    assert(!attempts);
    assert(fc_movie_panel(512,288));
    assert(!fc_movie_panel(640,398) && !fc_movie_panel(512,398) && !fc_movie_panel(640,288));
    const unsigned ids[]={154,157,161,155,156,162,159,154,160};
    for (unsigned i=0;i<9;i++) {
        assert(fc_menu_chime((FcMenuChime)i)==(ids[i]!=155));
        assert(last==ids[i] && played==i+1);
    }
    assert(!fc_menu_chime((FcMenuChime)-1) && !fc_menu_chime((FcMenuChime)9));
    assert(played==9);
    return 0;
}
