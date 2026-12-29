#include "ui/install_settings.h"
#include "ui/profile.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define make_directory(path) _mkdir(path)
#else
#include <sys/stat.h>
#define make_directory(path) mkdir(path,0700)
#endif

static void levels(unsigned effects,unsigned music,unsigned movie) {
    const FcInstallLevels value=fc_install_settings().levels;
    assert(value.effects==effects && value.music==music && value.movie==movie);
}

static void launch(const fc_profile_store *store,fc_profile_status expected) {
    fc_install_reset();

    assert(fc_install_settings().preferences.resolution==4 && !fc_install_settings().preferences.software);
    assert(!fc_install_settings().preferences.coloring_off && !fc_install_settings().preferences.fullscreen);
    assert(!fc_install_settings().preferences.debug_text && !fc_install_settings().preferences.processor);
    assert(!fc_install_settings().recovering && !fc_install_settings().player_saved);
    levels(63,63,63);
    int effects=-1,music=-1;
    fc_profile_status status=fc_profile_read_audio(store,&effects,&music);
    assert(status==expected);
    if (status==FC_PROFILE_OK) fc_install_restore_audio((uint8_t)effects,(uint8_t)music);
    else assert(effects==-1 && music==-1);
}

static void menu(void) {

    fc_install_set_recovery(1);
    assert(fc_install_settings().recovering);
    for (unsigned i=0;i<256;i++) {
        FcInstallLevels next={(uint8_t)i,(uint8_t)(255-i),(uint8_t)(i^0x55)};
        fc_install_save_levels(next);
        levels(i,255-i,i^0x55);
        fc_install_restore_audio(next.music,next.effects);
        levels(255-i,i,i^0x55);
    }
    FcInstallPreferences prefs={
        .resolution=0x12345678, .software=0xffaa5517,
        .coloring_off=1, .fullscreen=2, .debug_text=3, .processor=4
    };
    for (unsigned i=0;i<sizeof prefs.player;i++) prefs.player[i]=(uint8_t)(0x80+i);
    fc_install_save_preferences(prefs);
    memset(&prefs,0,sizeof prefs);
    assert(fc_install_settings().player_saved && fc_install_settings().preferences.software==0xffaa5517);
    assert(fc_install_settings().preferences.resolution==0x12345678);
    assert(fc_install_settings().preferences.coloring_off==1 && fc_install_settings().preferences.fullscreen==2);
    assert(fc_install_settings().preferences.debug_text==3 && fc_install_settings().preferences.processor==4);
    for (unsigned i=0;i<sizeof prefs.player;i++) assert(fc_install_settings().preferences.player[i]==0x80+i);
    fc_install_set_recovery(0);
    assert(!fc_install_settings().recovering);
}

static void open_profile(fc_profile_store *store,const char *folder) {
    assert(fc_profile_init(store)==FC_PROFILE_OK);
    const char *name=strrchr(store->directory,'/');
    assert(name && !strcmp(name+1,folder));
}

static void paths(void) {
    static const struct {
        FcInstallDirectory kind;
        const char *root;
    } cases[]={
        {FC_PATH_GAME,"C:\\\\"},
        {FC_PATH_MISSIONS,"C:\\\\Missions\\"},
        {FC_PATH_MOVIES,"C:\\\\Movies\\"},
        {FC_PATH_MEDIA_MISSIONS,".\\\\FCopLAPD\\Missions\\"},
        {FC_PATH_MEDIA_VIDEO,".\\\\Video\\"}
    };
    static const char *const files[]={NULL,"","controls.txt","LdLax2.bmp","GlblData","Intro.avi","a%sn%ld"};
    for (size_t i=0;i<sizeof cases/sizeof *cases;i++) {
        char path[265],expected[265];
        const FcInstallDirectory kind=cases[i].kind;
        size_t base=strlen(cases[i].root);
        for (size_t j=0;j<sizeof files/sizeof *files;j++) {
            const char *name=files[j];
            strcpy(expected,cases[i].root);
            if (name) strcat(expected,name);
            size_t length=strlen(expected);
            memset(path,'?',sizeof path);
            assert(!fc_install_path(path,length,kind,name));
            for (size_t k=0;k<sizeof path;k++) assert(path[k]=='?');
            assert(fc_install_path(path,length+1,kind,name));
            assert(!strcmp(path,expected) && path[length+1]=='?');
            if (name) {
                strcpy(path,name);
                assert(fc_install_path(path,sizeof path,kind,path));
                assert(!strcmp(path,expected));
            }
        }
        memset(expected,'x',sizeof expected);
        expected[264-base]=0;
        assert(!fc_install_path(path,264,kind,expected));
        expected[263-base]=0;
        path[264]='!';
        assert(fc_install_path(path,264,kind,expected));
        assert(!strncmp(path,cases[i].root,base) && !strcmp(path+base,expected) && path[264]=='!');
    }
    char previous[]="abc";
    assert(!fc_install_path(previous,sizeof previous,(FcInstallDirectory)99,NULL));
    assert(!fc_install_path(previous,0,FC_PATH_GAME,NULL));
    assert(!fc_install_path(NULL,sizeof previous,FC_PATH_GAME,NULL));
    assert(!strcmp(previous,"abc"));
}

int main(void) {
    paths();

    /* The test runner creates an empty executable directory for this check.
       Claim each profile directory before placing a record in it. */
    const char *legacy="OpenFC-preview-profile",*current="OpenFCEngine-profile";
    fc_profile_store store,old;
    open_profile(&store,current);
    launch(&store,FC_PROFILE_EMPTY);
    levels(63,63,63);
    menu();

    assert(!make_directory(legacy));
    open_profile(&old,legacy);
    assert(fc_profile_write_audio(&old,0,127)==FC_PROFILE_OK);
    open_profile(&store,legacy);
    launch(&store,FC_PROFILE_OK);
    levels(0,127,63);
    menu();

    assert(!make_directory(current));
    open_profile(&store,current);
    launch(&store,FC_PROFILE_EMPTY);
    levels(63,63,63);
    fc_profile_preferences changes={.save_audio=1,.effects=111,.music=7};
    assert(fc_profile_write_preferences(&store,changes)==FC_PROFILE_OK);
    open_profile(&store,current);
    launch(&store,FC_PROFILE_OK);
    levels(111,7,63);
    menu();

    FILE *f=fopen("OpenFCEngine-profile/audio.fcp","wb");
    assert(f && fputs("short",f)>=0 && !fclose(f));
    launch(&store,FC_PROFILE_CORRUPT);
    levels(63,63,63);
    launch(&old,FC_PROFILE_OK);
    levels(0,127,63);
    return 0;
}
