#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "ui/profile.h"
#include "platform/display_mode.h"
#include "resources/file_crc.h"
#include "rendering/opengl/texture_mode.h"
#include "rendering/opengl/appearance.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#endif

_Static_assert(sizeof(fc_profile_data)==184 && offsetof(fc_profile_data,saved_utc)==72 &&
               offsetof(fc_profile_data,label)==84,"slot metadata");
_Static_assert(sizeof(fc_profile_preferences)==132 && offsetof(fc_profile_preferences,layout)==40 &&
               offsetof(fc_profile_preferences,camera)==124,"preference draft");
_Static_assert(sizeof(fc_pad_layout)==15 && sizeof(fc_camera_options)==4,"control records");

static const char *fault_phase;
static int crash_now;
static unsigned fault_skip;
static int fault_once;
static fc_profile_store *competing_writer;
#ifdef _WIN32
static wchar_t long_root[MAX_PATH],stale_name[10];
static unsigned observed_writes;

/* The writer still holds the file exclusively at after-write. Enumerate
   the real sibling rather than trying to open it or assuming Wine enforces
   the native path limit. Only the dedicated --long process sets long_root. */
static void check_sibling(void) {
    wchar_t pattern[MAX_PATH],expected[10];
    assert(swprintf(pattern,MAX_PATH,L"%ls/*",long_root)>0);
    assert(swprintf(expected,10,L".%08x",(unsigned)GetCurrentProcessId()^(observed_writes+2))==9);
    WIN32_FIND_DATAW row;
    HANDLE dir=FindFirstFileW(pattern,&row);
    assert(dir!=INVALID_HANDLE_VALUE);
    unsigned seen=0;
    do {
        const wchar_t *name=row.cFileName;
        if(name[0]!=L'.' || !wcscmp(name,L".") || !wcscmp(name,L"..") || !wcscmp(name,stale_name))continue;
        size_t length=wcslen(long_root)+1+wcslen(name);
        if(length!=247 || wcscmp(name,expected)){
            fprintf(stderr,"unexpected sibling %ls (%zu UTF-16 units), expected %ls (247)\n",name,length,expected);
            exit(EXIT_FAILURE);
        }
        seen++;
    } while(FindNextFileW(dir,&row));
    assert(GetLastError()==ERROR_NO_MORE_FILES && FindClose(dir) && seen==1);
    observed_writes++;
}
#endif
void fc_test_profile_fault(int (*hook)(const char *));
static int fc_profile_test_fault(const char *phase) {
#ifdef _WIN32
    if(*long_root && !strcmp(phase,"after-write"))check_sibling();
#endif
    if(competing_writer && !strcmp(phase,"before-replace")){
        fc_profile_store *s=competing_writer;
        competing_writer=NULL;
        assert(fc_profile_write_display(s,1,1,1)==FC_PROFILE_OK);
    }
    if(!fault_phase || strcmp(phase,fault_phase)) return 0;
    if(fault_skip){fault_skip--;return 0;}
    if(fault_once)fault_phase=NULL;
    if(crash_now) _Exit(91);
    return 1;
}
static FILE *open_utf8(const char *p,const char *mode) {
#ifdef _WIN32
    wchar_t w[8192],m[8];
    assert(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,p,-1,w,8192));
    assert(MultiByteToWideChar(CP_UTF8,0,mode,-1,m,8)); return _wfopen(w,m);
#else
    return fopen(p,mode);
#endif
}
static void fill(uint8_t p[68],unsigned seed) {
    for(unsigned i=0;i<68;i++) p[i]=(uint8_t)(seed+i*3u);
    p[0]=seed%6; p[1]=seed%8; p[2]=8; p[3]=seed%2;
    for(unsigned i=0;i<6;i++) {p[7+i]=10; p[13+i]=(seed+i)%10;}
    p[19]=1+seed%2; p[20]=seed%4; p[21]=(seed+1)%4;
    p[22]=0; p[23]=5; p[24]=16; p[25]=21; p[26]=32; p[27]=36; p[36]=seed%2;
}
static void path(char *out,const fc_profile_store *s,const char *name) { assert(snprintf(out,8192,"%s/%s",s->directory,name)<8192); }
static void raw_write(const char *p,const void *data,size_t n) { FILE *f=open_utf8(p,"wb");assert(f);assert(fwrite(data,1,n,f)==n);assert(!fclose(f)); }
static void raw_read(const char *p,uint8_t data[104]) { FILE *f=open_utf8(p,"rb");assert(f);assert(fread(data,1,104,f)==104);assert(fgetc(f)==EOF);assert(!fclose(f)); }

static void previous_folder(const fc_profile_store *fresh,const char *name,const char *legacy,
                            fc_profile_status (*init)(fc_profile_store *)) {
    char old[8192];
    const char *leaf=strrchr(fresh->directory,'/');
    assert(leaf && !strcmp(leaf+1,name));
    int prefix=(int)(leaf+1-fresh->directory);
    assert(snprintf(old,sizeof old,"%.*s%s",prefix,fresh->directory,legacy)<(int)sizeof old);
    fc_profile_store active;
    fc_profile_data first,loaded;
    assert(fc_profile_load(fresh,1,&first)==FC_PROFILE_OK);
#ifdef _WIN32
    wchar_t current_dir[8192],old_dir[8192];
    assert(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,fresh->directory,-1,current_dir,8192));
    assert(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,old,-1,old_dir,8192));
    assert(MoveFileW(current_dir,old_dir));
#else
    assert(!rename(fresh->directory,old));
#endif
    assert(init(&active)==FC_PROFILE_OK && !strcmp(active.directory,old));
    assert(fc_profile_load(&active,1,&loaded)==FC_PROFILE_OK);
    assert(!memcmp(first.progress,loaded.progress,sizeof first.progress));
    assert(fc_profile_save(&active,1,first.progress,0)==FC_PROFILE_EXISTS);
#ifdef _WIN32
    assert(CreateDirectoryW(current_dir,NULL));
#else
    assert(!symlink(old,fresh->directory));
    assert(init(&active)==FC_PROFILE_INVALID);
    assert(!unlink(fresh->directory));
    assert(!mkdir(fresh->directory,0700));
#endif
    assert(init(&active)==FC_PROFILE_OK && !strcmp(active.directory,fresh->directory));
    assert(fc_profile_load(&active,1,&loaded)==FC_PROFILE_EMPTY);
#ifdef _WIN32
    assert(RemoveDirectoryW(current_dir) && MoveFileW(old_dir,current_dir));
#else
    assert(!rmdir(fresh->directory));
    assert(!rename(old,fresh->directory));
#endif
    assert(fc_profile_load(fresh,1,&loaded)==FC_PROFILE_OK);
}
#ifdef _WIN32
static int long_profile(void) {
    fc_profile_store store;
    assert(fc_profile_init(&store)==FC_PROFILE_OK);
    /* 216 characters for the app, then /OpenFCEngine-profile and NUL. */
    assert(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,store.directory,-1,long_root,MAX_PATH)==238);
    assert(CreateDirectoryW(long_root,NULL));
    assert(swprintf(stale_name,10,L".%08x",(unsigned)GetCurrentProcessId()^1u)==9);
    wchar_t stale[MAX_PATH];
    assert(swprintf(stale,MAX_PATH,L"%ls/%ls",long_root,stale_name)==247);
    const char partial[]="unfinished";
    FILE *f=_wfopen(stale,L"wb");
    assert(f && fwrite(partial,1,sizeof partial,f)==sizeof partial && !fclose(f));

    uint8_t p[68];fill(p,1);
    assert(fc_profile_save(&store,1,p,0)==FC_PROFILE_OK);
    fill(p,2);
    assert(fc_profile_save(&store,1,p,1)==FC_PROFILE_OK);
    fc_profile_data slot;
    assert(fc_profile_load(&store,1,&slot)==FC_PROFILE_OK && !memcmp(slot.progress,p,sizeof p));
    int a=1,b=1;
    assert(fc_profile_write_audio(&store,40,70)==FC_PROFILE_OK);
    assert(fc_profile_scene(&store,&a,&b,1)==FC_PROFILE_OK);
    assert(fc_profile_presentation(&store,&a,&b,1)==FC_PROFILE_OK);
    assert(fc_profile_read_audio(&store,&a,&b)==FC_PROFILE_OK && a==40 && b==70);
    assert(fc_profile_scene(&store,&a,&b,0)==FC_PROFILE_OK && a==1 && b==1);
    a=b=-1;
    assert(fc_profile_presentation(&store,&a,&b,0)==FC_PROFILE_OK && a==1 && b==1);
    assert(observed_writes==5);
    f=_wfopen(stale,L"rb");
    char copy[sizeof partial];
    assert(f && fread(copy,1,sizeof copy,f)==sizeof copy && fgetc(f)==EOF && !fclose(f));
    assert(!memcmp(copy,partial,sizeof partial));
    puts("PASS 216-character app, five 247-character temporary paths, stale collision and slot overwrite");
    return 0;
}
#endif
/* Independent bit-at-a-time reference for files shared with older builds. */
static uint32_t crc32(const uint8_t *p,size_t n){
    uint32_t crc=UINT32_MAX;
    for(size_t i=0;i<n;i++){
        crc^=p[i];
        for(int j=0;j<8;j++)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1u)));
    }
    return ~crc;
}
static void check_file_crc(void){
    uint8_t data[256];
    for(unsigned i=0;i<sizeof data;i++)data[i]=(uint8_t)i;
    assert(fc_file_crc32("123456789",9)==0xcbf43926u);
    for(size_t n=0;n<=sizeof data;n++)
        assert(fc_file_crc32(data,n)==crc32(data,n));
}
static void checksum(uint8_t p[104]) { memset(p+32,0,4);uint32_t c=crc32(p,104);for(unsigned i=0;i<4;i++)p[32+i]=(uint8_t)(c>>(8*i)); }
static void rejected(const fc_profile_store *s,unsigned slot,fc_profile_status expected) {
    fc_profile_data value,before;memset(&value,0xa5,sizeof value);before=value;
    assert(fc_profile_load(s,slot,&value)==expected);assert(!memcmp(&value,&before,sizeof value));
}
static void controller_clicks(const fc_profile_store *store,const char *file){
    uint8_t raw[104],bad[104];
    fc_pad_layout restored;
    for(unsigned clicks=1;clicks<=3;clicks++){
        fc_pad_layout layout={{2,6,7,1,0,9,4,5,8,3,FC_PAD_UNUSED,FC_PAD_UNUSED},25,FC_STICK_CLASSIC,FC_STICK_OFF};
        layout.deadzone=30;
        if(clicks&1)assert(fc_pad_bind(&layout,2,FC_PAD_L3));
        if(clicks&2)assert(fc_pad_bind(&layout,3,FC_PAD_R3));
        int direct=clicks&1;
        assert(fc_profile_controller(store,&direct,&layout,1)==FC_PROFILE_OK);
        raw_read(file,raw);
        assert(raw[16]==14 && raw[36]==direct && raw[37]==30);
        assert(!memcmp(raw+38,layout.binding,12));
        direct=-1;
        assert(fc_profile_controller(store,&direct,&restored,0)==FC_PROFILE_OK);
        assert(direct==(int)(clicks&1) && !memcmp(&restored,&layout,sizeof layout));
    }
    /* A shortened layout would drop an action. Invalid sizes and click
       assignments must fail even when the file has a fresh checksum. */
    const uint8_t invalid[][2]={{16,12},{16,13},{16,15},{48,FC_PAD_UNUSED},{49,2},{49,10}};
    fc_pad_layout defaults={{0,1,2,3,4,5,6,7,8,9,FC_PAD_UNUSED,FC_PAD_UNUSED},25,FC_STICK_CLASSIC,FC_STICK_OFF};
    restored=defaults;
    int direct=0;
    for(unsigned i=0;i<sizeof invalid/sizeof invalid[0];i++){
        memcpy(bad,raw,sizeof bad);
        bad[invalid[i][0]]=invalid[i][1];
        checksum(bad);
        raw_write(file,bad,sizeof bad);
        assert(fc_profile_controller(store,&direct,&restored,0)==FC_PROFILE_UNSUPPORTED);
        assert(direct==0 && !memcmp(&restored,&defaults,sizeof restored));
    }
    raw[49]^=1;
    raw_write(file,raw,sizeof raw);
    assert(fc_profile_controller(store,&direct,&restored,0)==FC_PROFILE_CORRUPT);
    assert(direct==0 && !memcmp(&restored,&defaults,sizeof restored));
    assert(fc_profile_controller(store,&direct,&defaults,1)==FC_PROFILE_OK);
    raw_read(file,raw);
    assert(raw[16]==12 && !memcmp(raw+38,defaults.binding,10) && !raw[48] && !raw[49]);
    assert(fc_profile_controller(store,&direct,&restored,0)==FC_PROFILE_OK);
    assert(!direct && !memcmp(&restored,&defaults,sizeof restored));
    puts("PASS stick-click layouts, damaged extension rejection and compact reset");
}
static void controller_unbound(const fc_profile_store *store,const char *file){
    uint8_t raw[104],bad[104];
    fc_pad_layout layout=FC_PAD_LAYOUT_CLASSIC,defaults=FC_PAD_LAYOUT_DEFAULT,restored;
    layout.deadzone=35;
    /* Clear Classic Map on R3. Both stick clicks are now free. */
    assert(fc_pad_unbind(&layout,3));
    int direct=1;
    assert(fc_profile_controller(store,&direct,&layout,1)==FC_PROFILE_OK);
    raw_read(file,raw);
    assert(raw[16]==16 && raw[36]==1 && raw[37]==35 && raw[47]==FC_PAD_UNUSED &&
           raw[49]==FC_PAD_UNUSED && fc_pad_report_chord(&layout));
    assert(!memcmp(raw+38,layout.binding,12) && raw[50]==8 && !raw[51]);
    direct=0;
    assert(fc_profile_controller(store,&direct,&restored,0)==FC_PROFILE_OK);
    assert(direct==1 && !memcmp(&restored,&layout,sizeof restored));
    raw_read(file,bad);
    assert(!memcmp(raw,bad,sizeof raw));

    /* A valid CRC cannot substitute for explicit, exact unbound bits.
       Test even a complete layout with the 16-byte form and an empty mask. */
    const uint8_t invalid[][2]={{16,12},{16,14},{16,15},{16,17},{19,255},{49,2},{49,10},
                                {50,0},{50,9},{51,4},{47,3}};
    direct=0;
    restored=defaults;
    for(unsigned i=0;i<sizeof invalid/sizeof invalid[0];i++){
        memcpy(bad,raw,sizeof bad);
        bad[invalid[i][0]]=invalid[i][1];
        if(invalid[i][0]==47)bad[50]=0;
        checksum(bad);
        raw_write(file,bad,sizeof bad);
        assert(fc_profile_controller(store,&direct,&restored,0)==FC_PROFILE_UNSUPPORTED);
        assert(!direct && !memcmp(&restored,&defaults,sizeof restored));
    }
    raw_write(file,raw,sizeof raw-1);
    assert(fc_profile_controller(store,&direct,&restored,0)==FC_PROFILE_CORRUPT);
    raw[50]^=8;
    raw_write(file,raw,sizeof raw);
    assert(fc_profile_controller(store,&direct,&restored,0)==FC_PROFILE_CORRUPT);
    assert(!direct && !memcmp(&restored,&defaults,sizeof restored));

    /* Preserve edits while using Legacy Keys, including both mask bytes.
       Filling the last gap restores the older payload lengths. */
    assert(fc_pad_bind(&layout,0,FC_PAD_L3) && fc_pad_unbind(&layout,9));
    assert(fc_profile_controller(store,&direct,&layout,1)==FC_PROFILE_OK);
    raw_read(file,raw);
    assert(raw[16]==16 && raw[48]==0 && raw[50]==8 && raw[51]==2);
    direct=1;
    assert(fc_profile_controller(store,&direct,&restored,0)==FC_PROFILE_OK);
    assert(!direct && !memcmp(&restored,&layout,sizeof restored));
    assert(fc_pad_bind(&restored,9,5) && fc_pad_bind(&restored,3,9));
    assert(fc_profile_controller(store,&direct,&restored,1)==FC_PROFILE_OK);
    raw_read(file,raw);
    assert(raw[16]==14 && !raw[50] && !raw[51]);
    assert(fc_pad_bind(&restored,0,4));
    assert(fc_profile_controller(store,&direct,&restored,1)==FC_PROFILE_OK);
    raw_read(file,raw);
    assert(raw[16]==12 && !raw[48] && !raw[49] && !raw[50] && !raw[51]);
    puts("PASS cleared controller actions, explicit mask checks, both mask bytes and compact restore");
}
static void controller_sticks(const fc_profile_store *store,const char *file){
    uint8_t raw[104],bad[104];
    fc_pad_layout saved=FC_PAD_LAYOUT_DEFAULT,copy;
    assert(fc_pad_bind(&saved,0,FC_PAD_L3));
    for(int left=0;left<FC_STICK_ROLES;left++)for(int right=0;right<FC_STICK_ROLES;right++){
        saved.left_stick=left;
        saved.right_stick=right;
        for(int partial=0;partial<2;partial++){
            int direct=!partial;
            fc_pad_layout edit=saved;
            if(partial)assert(fc_pad_unbind(&edit,9));
            assert(fc_profile_controller(store,&direct,&edit,1)==FC_PROFILE_OK);
            raw_read(file,raw);
            int compact=left==FC_STICK_CLASSIC && right==FC_STICK_OFF;
            assert(raw[16]==(compact?(partial?16:14):18) && !raw[50] && raw[51]==partial*2);
            if(!compact)assert(raw[52]==left && raw[53]==right);
            direct=-1;
            assert(fc_profile_controller(store,&direct,&copy,0)==FC_PROFILE_OK);
            assert(direct==!partial && fc_pad_same_layout(&copy,&edit));
        }
    }
    /* A legacy tilt can coexist with a non-default left role. Its action
       cannot silently share the axis with a right movement assignment. */
    assert(fc_pad_bind(&saved,9,FC_PAD_OLD_TILT));
    int direct=1;
    assert(fc_profile_controller(store,&direct,&saved,1)==FC_PROFILE_OK);
    raw_read(file,raw);
    assert(raw[16]==18 && !raw[50] && !raw[51]);
    assert(fc_profile_controller(store,&direct,&copy,0)==FC_PROFILE_OK && fc_pad_same_layout(&copy,&saved));
    const uint8_t invalid[][2]={{16,17},{16,19},{50,2},{51,1},{52,FC_STICK_ROLES},{53,255},{53,FC_STICK_TURN}};
    direct=0;
    fc_pad_defaults(&copy);
    const fc_pad_layout before=copy;
    for(unsigned i=0;i<sizeof invalid/sizeof invalid[0];i++){
        memcpy(bad,raw,sizeof bad);
        bad[invalid[i][0]]=invalid[i][1];
        checksum(bad);
        raw_write(file,bad,sizeof bad);
        assert(fc_profile_controller(store,&direct,&copy,0)==FC_PROFILE_UNSUPPORTED);
        assert(!direct && fc_pad_same_layout(&copy,&before));
    }
    raw[52]^=1;
    raw_write(file,raw,sizeof raw);
    assert(fc_profile_controller(store,&direct,&copy,0)==FC_PROFILE_CORRUPT);
    assert(!direct && fc_pad_same_layout(&copy,&before));
    puts("PASS all 25 stick pairs, complete and cleared buttons, old tilt and invalid record isolation");
}
static void controller_presets(const fc_profile_store *store,const char *file){
    fc_pad_layout layouts[]={FC_PAD_LAYOUT_DEFAULT,FC_PAD_LAYOUT_CLASSIC,
        {{0,1,2,3,4,5,6,7,8,9,255,255},25,FC_STICK_CLASSIC,FC_STICK_OFF},
        {{2,6,7,1,0,9,4,5,8,3,255,255},25,FC_STICK_CLASSIC,FC_STICK_OFF}};
    for(unsigned i=0;i<4;i++){
        fc_pad_layout copy;
        int direct=1;
        uint8_t raw[104];
        assert(fc_profile_controller(store,&direct,&layouts[i],1)==FC_PROFILE_OK);
        raw_read(file,raw);
        assert(raw[16]==(i<2?14:12));
        assert(fc_profile_controller(store,&direct,&copy,0)==FC_PROFILE_OK);
        assert(!memcmp(&copy,&layouts[i],sizeof copy));
        for(int action=0;action<FC_PAD_ACTIONS;action++)assert(fc_pad_unbind(&copy,action));
        assert(fc_profile_controller(store,&direct,&copy,1)==FC_PROFILE_OK);
        raw_read(file,raw);
        assert(raw[16]==16 && raw[50]==255 && raw[51]==3);
        assert(fc_profile_controller(store,&direct,&copy,0)==FC_PROFILE_OK);
        assert(fc_pad_unbound_mask(&copy)==1023);
    }
    puts("PASS saved R3 and previous tilt presets, clearing all actions and keeping both clicks free");
}
static void competing_create(const fc_profile_store *store){
    fc_profile_store other=*store;
    int n=snprintf(other.directory,sizeof other.directory,"%s/competing",store->directory);
    assert(n>0 && (size_t)n<sizeof other.directory);
    fc_profile_preferences write={.save_display=1,.mode=1,.scale=1,.bars=1};
    competing_writer=&other;
    assert(fc_profile_write_preferences(&other,write)==FC_PROFILE_EXISTS);
    assert(!competing_writer);
    int mode=-1,scale=-1,bars=-1;
    assert(fc_profile_read_display(&other,&mode,&scale,&bars)==FC_PROFILE_OK);
    assert(mode==1 && scale==1 && bars==1);
    /* A second writer may also create the display record while this
       process is working on an earlier file in the same save. */
    n=snprintf(other.directory,sizeof other.directory,"%s/competing-batch",store->directory);
    assert(n>0 && (size_t)n<sizeof other.directory);
    write.save_recording=write.record=1;
    competing_writer=&other;
    assert(fc_profile_write_preferences(&other,write)==FC_PROFILE_EXISTS);
    assert(!competing_writer && !other.unrecovered);
    int record=-1;
    assert(fc_profile_recording(&other,&record,0)==FC_PROFILE_EMPTY);
    assert(fc_profile_read_display(&other,&mode,&scale,&bars)==FC_PROFILE_OK);
    puts("PASS another instance created the same display record without being rolled back");
}
static void upscaling(const fc_profile_store *store){
    fc_profile_store s=*store;
    int n=snprintf(s.directory,sizeof s.directory,"%s/upscaling-test",store->directory);
    assert(n>0 && (size_t)n<sizeof s.directory);
    /* A profile with the original presentation and ten-button controller
       records needs no migration. Reading it leaves the selected default alone. */
    fc_profile_preferences legacy={
        .save_presentation=1,.look=31,.pad=1,.save_controller=1,.direct=1,
        .layout={{0,1,2,3,4,5,6,7,8,9,255,255},25,FC_STICK_CLASSIC,FC_STICK_OFF}
    };
    assert(fc_profile_write_preferences(&s,legacy)==FC_PROFILE_OK);
    int value=FC_TEXTURE_4X;
    assert(fc_profile_upscaling(&s,&value,0)==FC_PROFILE_EMPTY && value==FC_TEXTURE_4X);
    assert(fc_profile_upscaling(NULL,&value,0)==FC_PROFILE_INVALID);
    assert(fc_profile_upscaling(&s,NULL,1)==FC_PROFILE_INVALID);
    char file[8192],appearance[8192],controller[8192];
    path(file,&s,"upscaling.fcp");
    path(appearance,&s,"presentation.fcp");
    path(controller,&s,"controller.fcp");
    uint8_t prior_look[104],prior_pad[104],record[104],copy[104];
    raw_read(appearance,prior_look);raw_read(controller,prior_pad);
    assert(prior_look[16]==2 && prior_pad[16]==12);
    const int modes[]={FC_TEXTURE_ORIGINAL,FC_TEXTURE_2X,FC_TEXTURE_4X,FC_TEXTURE_4X_SHARP};
    const uint8_t ids[]={0,2,3,4};
    for(unsigned i=0;i<sizeof modes/sizeof modes[0];i++){
        value=modes[i];
        assert(fc_profile_upscaling(&s,&value,1)==FC_PROFILE_OK);
        raw_read(file,record);
        assert(record[12]==9 && record[16]==1 && record[36]==ids[i]);
        value=-1;
        assert(fc_profile_upscaling(&s,&value,0)==FC_PROFILE_OK && value==modes[i]);
    }
    raw_read(appearance,copy);assert(!memcmp(copy,prior_look,104));
    raw_read(controller,copy);assert(!memcmp(copy,prior_pad,104));
    legacy.look=0;legacy.pad=0;
    assert(fc_profile_write_preferences(&s,legacy)==FC_PROFILE_OK);
    const int invalid[]={-1,FC_TEXTURE_DIRECT,FC_TEXTURE_COUNT,255,256};
    for(unsigned i=0;i<sizeof invalid/sizeof invalid[0];i++){
        value=invalid[i];
        assert(fc_profile_upscaling(&s,&value,1)==FC_PROFILE_INVALID);
    }
    raw_read(file,copy);assert(!memcmp(copy,record,104));
    /* ID 5 belonged to a retired 4x option. No rewrite on load. */
    memcpy(copy,record,104);copy[36]=5;checksum(copy);raw_write(file,copy,104);
    assert(fc_profile_upscaling(&s,&value,0)==FC_PROFILE_OK && value==FC_TEXTURE_4X);
    uint8_t prior[104];
    raw_read(file,prior);assert(!memcmp(copy,prior,104));
    /* A checksum alone cannot admit a private mode, another record kind,
       a longer payload or an unknown extension in the reserved bytes. */
    const uint8_t changes[][2]={{36,1},{36,6},{36,255},{12,6},{16,2},{37,1}};
    value=FC_TEXTURE_2X;
    for(unsigned i=0;i<sizeof changes/sizeof changes[0];i++){
        memcpy(copy,record,104);copy[changes[i][0]]=changes[i][1];checksum(copy);
        raw_write(file,copy,104);
        assert(fc_profile_upscaling(&s,&value,0)==FC_PROFILE_UNSUPPORTED && value==FC_TEXTURE_2X);
    }
    record[32]^=1;raw_write(file,record,104);
    assert(fc_profile_upscaling(&s,&value,0)==FC_PROFILE_CORRUPT && value==FC_TEXTURE_2X);
    raw_write(file,record,103);
    assert(fc_profile_upscaling(&s,&value,0)==FC_PROFILE_CORRUPT && value==FC_TEXTURE_2X);
    int look=-1,pad=-1;
    assert(fc_profile_presentation(&s,&look,&pad,0)==FC_PROFILE_OK && !look && !pad);
    puts("PASS independent upscaling, legacy profile, invalid and missing selections");
}
static void hd_details(const fc_profile_store *store){
    fc_profile_store s=*store;
    int n=snprintf(s.directory,sizeof s.directory,"%s/details-test",store->directory);
    assert(n>0 && (size_t)n<sizeof s.directory);
    int preset=FC_LOOK_CLASSIC,texture=FC_TEXTURE_ORIGINAL;
    fc_look_switch(&preset,&texture);
    assert(texture==FC_TEXTURE_4X && fc_look_details(preset)==(FC_LOOK_GLOW|FC_LOOK_DYNAMIC));
    /* A profile with the original presentation and texture records can
       predate the separate lighting choices. Leave those choices unset. */
    fc_profile_preferences initial={
        .save_presentation=1,.look=preset&FC_LOOK_ALL,.pad=1,
        .save_upscaling=1,.texture=texture
    };
    assert(fc_profile_write_preferences(&s,initial)==FC_PROFILE_OK);
    char file[8192],appearance[8192],upscale[8192];
    path(file,&s,"details.fcp");path(appearance,&s,"presentation.fcp");path(upscale,&s,"upscaling.fcp");
    uint8_t prior_look[104],prior_mode[104],record[104],copy[104];
    raw_read(appearance,prior_look);raw_read(upscale,prior_mode);
    int value=-1;
    assert(fc_profile_details(&s,&value,0)==FC_PROFILE_EMPTY && value==-1);
    assert(fc_profile_visuals(&s,&value,0)==FC_PROFILE_EMPTY && value==-1);
    assert(!(FC_LOOK_CLASSIC&FC_LOOK_EXTRAS) && (preset&FC_LOOK_EXTRAS)==FC_LOOK_EFFECTS);
    assert(!strcmp(fc_look_preset(initial.look,texture),"CUSTOM"));
    const int flags[]={FC_LOOK_GLOW,FC_LOOK_DYNAMIC,FC_LOOK_DETAIL_MASK,0};
    for(unsigned i=0;i<sizeof flags/sizeof flags[0];i++){
        fc_profile_preferences edit={.save_details=1,.details=flags[i]};
        assert(fc_profile_write_preferences(&s,edit)==FC_PROFILE_OK);
        raw_read(file,record);
        assert(record[12]==10 && record[16]==1 && record[36]==(flags[i]>>5));
        value=-1;
        assert(fc_profile_details(&s,&value,0)==FC_PROFILE_OK && value==flags[i]);
        /* Even the old Enhanced pair stays unchanged until explicitly reselected. */
        assert(!strcmp(fc_look_preset(initial.look|value,texture),"CUSTOM"));
        assert(fc_profile_visuals(&s,&value,0)==FC_PROFILE_EMPTY);
    }
    fc_look_switch(&preset,&texture);
    assert(preset==FC_LOOK_CLASSIC && texture==FC_TEXTURE_ORIGINAL);
    raw_read(appearance,copy);assert(!memcmp(copy,prior_look,104));
    raw_read(upscale,copy);assert(!memcmp(copy,prior_mode,104));
    const int invalid[]={-1,FC_LOOK_MENU,32,2048,8192};
    for(unsigned i=0;i<sizeof invalid/sizeof invalid[0];i++){
        value=invalid[i];
        assert(fc_profile_details(&s,&value,1)==FC_PROFILE_INVALID);
    }
    raw_read(file,copy);assert(!memcmp(copy,record,104));
    /* Preserve a legacy selection only when glows were actually active.
       Each record remains readable by the build that originally wrote it. */
    const uint8_t legacy[]={1,31,32,33,63,65,96,127};
    for(unsigned i=0;i<sizeof legacy;i++){
        uint8_t old[104];
        memcpy(old,record,104);old[36]=legacy[i];checksum(old);raw_write(file,old,104);
        value=-1;
        assert(fc_profile_details(&s,&value,0)==FC_PROFILE_OK);
        assert(value==((legacy[i]&0x60)==0x20?FC_LOOK_GLOW:0));
        raw_read(file,copy);assert(!memcmp(copy,old,104));
    }
    const uint8_t changes[][2]={{36,129},{36,192},{36,64},{12,6},{16,2},{37,1}};
    value=FC_LOOK_DYNAMIC;
    for(unsigned i=0;i<sizeof changes/sizeof changes[0];i++){
        memcpy(copy,record,104);copy[changes[i][0]]=changes[i][1];checksum(copy);
        raw_write(file,copy,104);
        assert(fc_profile_details(&s,&value,0)==FC_PROFILE_UNSUPPORTED && value==FC_LOOK_DYNAMIC);
    }
    record[32]^=1;raw_write(file,record,104);
    assert(fc_profile_details(&s,&value,0)==FC_PROFILE_CORRUPT && value==FC_LOOK_DYNAMIC);
    char visuals[8192];
    path(visuals,&s,"visuals.fcp");
    value=FC_LOOK_ACTORS;
    assert(fc_profile_details(&s,&value,1)==FC_PROFILE_INVALID);
    value=FC_LOOK_GLOW;
    assert(fc_profile_visuals(&s,&value,1)==FC_PROFILE_INVALID);
    value=FC_LOOK_EXTRAS;
    assert(fc_profile_visuals(&s,&value,1)==FC_PROFILE_INVALID); /* reserved brightness code */
    int all=fc_with_brightness(FC_LOOK_EFFECTS|FC_LOOK_DIM_FLASH,-FC_BRIGHT_STEPS);
    value=all;
    assert(fc_profile_visuals(&s,&value,1)==FC_PROFILE_OK);
    raw_read(visuals,record);
    assert(record[12]==12 && record[16]==4);
    value=0;
    assert(fc_profile_visuals(&s,&value,0)==FC_PROFILE_OK && value==all);
    /* Read old mixed records, but never accept the obsolete option on write. */
    memcpy(copy,record,sizeof copy);
    copy[38]|=1;checksum(copy);raw_write(visuals,copy,sizeof copy);
    value=0;
    assert(fc_profile_visuals(&s,&value,0)==FC_PROFILE_OK && value==all);
    value|=65536;
    assert(fc_profile_visuals(&s,&value,1)==FC_PROFILE_INVALID);
    copy[38]|=2;checksum(copy);raw_write(visuals,copy,sizeof copy);
    assert(fc_profile_visuals(&s,&value,0)==FC_PROFILE_UNSUPPORTED);
    unsigned unsupported_offsets[]={12,16,36,39,40};
    for(unsigned i=0;i<sizeof unsupported_offsets/sizeof unsupported_offsets[0];i++){
        memcpy(copy,record,sizeof copy);copy[unsupported_offsets[i]]^=128;
        checksum(copy);raw_write(visuals,copy,sizeof copy);
        value=0;
        assert(fc_profile_visuals(&s,&value,0)==FC_PROFILE_UNSUPPORTED && value==0);
    }
    record[37]^=1;raw_write(visuals,record,sizeof record);
    assert(fc_profile_visuals(&s,&value,0)==FC_PROFILE_CORRUPT && value==0);
    puts("PASS independent lighting, active and bypassed legacy glows, invalid flags");
}
static void cameras(const fc_profile_store *store){
    char file[8192];path(file,store,"camera.fcp");
    fc_camera_options players[2]={{FC_CAMERA_REMEMBER,1,0,6},{6,127,1,3}};
    fc_camera_options defaults[2]={fc_camera_defaults(),fc_camera_defaults()},readback[2];
    memcpy(readback,defaults,sizeof readback);
    assert(fc_profile_camera(store,readback,0)==FC_PROFILE_EMPTY && !memcmp(readback,defaults,sizeof readback));
    assert(fc_profile_camera(store,players,1)==FC_PROFILE_OK);
    assert(fc_profile_camera(store,readback,0)==FC_PROFILE_OK && !memcmp(readback,players,sizeof readback));
    uint8_t raw[104],bad[104];
    raw_read(file,raw);
    assert(raw[12]==13 && raw[16]==8 && !memcmp(raw+36,(uint8_t[]){7,1,0,6,6,127,1,3},8));
    fc_camera_options invalid[]={{8,1,0,0},{0,0,1,0},{0,128,0,0},{0,1,2,0},{0,1,0,7}};
    for(unsigned i=0;i<sizeof invalid/sizeof invalid[0];i++){
        readback[i%2]=invalid[i];
        assert(fc_profile_camera(store,readback,1)==FC_PROFILE_INVALID);
        memcpy(readback,defaults,sizeof readback);
    }
    raw_read(file,bad);assert(!memcmp(raw,bad,sizeof raw));
    const uint8_t unsupported[][2]={{12,12},{16,7},{36,8},{37,0},{38,2},{39,7},
                                    {40,8},{41,128},{42,2},{43,7},{44,1}};
    for(unsigned i=0;i<sizeof unsupported/sizeof unsupported[0];i++){
        memcpy(bad,raw,sizeof raw);
        bad[unsupported[i][0]]=unsupported[i][1];
        checksum(bad);raw_write(file,bad,sizeof bad);
        assert(fc_profile_camera(store,readback,0)==FC_PROFILE_UNSUPPORTED);
        assert(!memcmp(readback,defaults,sizeof readback));
    }
    raw[43]^=1;raw_write(file,raw,sizeof raw);
    assert(fc_profile_camera(store,readback,0)==FC_PROFILE_CORRUPT && !memcmp(readback,defaults,sizeof readback));
    puts("PASS independent camera choices, missing record, malformed fields and failed reads preserve both players");
}
static void preferences(const fc_profile_store *store){
    fc_profile_store s=*store;
    int n=snprintf(s.directory,sizeof s.directory,"%s/preferences-test",store->directory);
    assert(n>0 && (size_t)n<sizeof s.directory);
    const char *names[]={"scene.fcp","recording.fcp","audio.fcp","controller.fcp","presentation.fcp",
                         "upscaling.fcp","details.fcp","mix.fcp","visuals.fcp","camera.fcp","display.fcp"};
    const char *phases[]={"after-write","after-flush","before-replace","after-replace"};
    enum { count=sizeof names/sizeof names[0], display=count-1 };
    uint8_t prior[count][104],current[104];
    char file[8192];
    fc_profile_preferences e={
        .save_scene=1,.height=1,.aspect=1,.save_recording=1,.record=1,
        .save_audio=1,.effects=70,.music=57,.save_controller=1,.direct=1,.layout=FC_PAD_LAYOUT_DEFAULT,
        .save_presentation=1,.look=7,.pad=1,.save_upscaling=1,.texture=FC_TEXTURE_2X,
        .save_details=1,.details=FC_LOOK_GLOW,
        .save_mix=1,.speech=60,.limiter=1,
        .save_visuals=1,.visuals=FC_LOOK_ACTORS,
        .save_camera=1,.camera={{7,1,1,6},{3,127,0,0}},
        .save_display=1,.mode=1,.scale=1,.bars=1
    };
    fc_profile_preferences original=e;
    for(unsigned existing=0;existing<2;existing++){
        for(unsigned phase=0;phase<4;phase++)for(unsigned failed=0;failed<count;failed++){
            fault_skip=failed;fault_once=1;fault_phase=phases[phase];
            assert(fc_profile_write_preferences(&s,e)==FC_PROFILE_IO);
            assert(!fault_phase);
            for(unsigned i=0;i<count;i++){
                path(file,&s,names[i]);
                if(!existing)assert(!open_utf8(file,"rb"));
                else {raw_read(file,current);assert(!memcmp(prior[i],current,104));}
            }
        }
        fault_once=0;
        if(existing){
            /* Reject the last display write and keep failing during rollback. */
            fault_skip=display;fault_phase="before-replace";
            assert(fc_profile_write_preferences(&s,e)==FC_PROFILE_PARTIAL);
            fault_phase=NULL;
            /* The player put all earlier choices back to their live values.
               Only display still looks changed to the Preferences UI. */
            fc_profile_preferences revised=original;
            revised.save_scene=revised.save_recording=revised.save_audio=0;
            revised.save_controller=revised.save_presentation=revised.save_upscaling=0;
            revised.save_details=revised.save_mix=revised.save_visuals=revised.save_camera=0;
            revised.mode=e.mode;
            fc_profile_retry_preferences(&s,&revised);
            unsigned still_pending=s.unrecovered;
            assert(revised.save_upscaling && (still_pending&(1u<<9)) && !(still_pending&(1u<<2)));
            assert(revised.save_details && (still_pending&(1u<<10)));
            assert(revised.save_mix && (still_pending&(1u<<11)));
            assert(revised.save_visuals && (still_pending&(1u<<12)));
            assert(revised.save_camera && (still_pending&(1u<<13)));
            fault_once=1;fault_phase="after-flush";
            assert(fc_profile_write_preferences(&s,revised)==FC_PROFILE_IO);
            assert(!fault_phase && s.unrecovered==still_pending);
            assert(fc_profile_write_preferences(&s,revised)==FC_PROFILE_OK);
            for(unsigned i=0;i<display;i++){
                path(file,&s,names[i]);raw_read(file,current);
                assert(!memcmp(prior[i]+36,current+36,68));
            }
            assert(!s.unrecovered);
            puts("PASS revised draft after incomplete rollback restores reverted choices");
        }
        assert(fc_profile_write_preferences(&s,e)==FC_PROFILE_OK);
        for(unsigned i=0;i<count;i++){path(file,&s,names[i]);raw_read(file,prior[i]);}
        assert(prior[0][36]==e.height && prior[1][36]==e.record && prior[2][36]==e.effects &&
               prior[3][36]==e.direct && prior[4][36]==e.look && prior[5][36]==e.texture &&
               prior[6][36]==(e.details>>5) && prior[7][36]==e.speech &&
               prior[7][37]==e.limiter && prior[display][36]==e.mode);
        int saved=-1;
        assert(fc_profile_visuals(&s,&saved,0)==FC_PROFILE_OK && saved==e.visuals);
        fc_camera_options camera[2];
        assert(fc_profile_camera(&s,camera,0)==FC_PROFILE_OK && !memcmp(camera,e.camera,sizeof camera));
        e.camera[0]=fc_camera_defaults();
        e.camera[1].cycle=2;
        e.visuals=0;
        e.height=2;e.record=0;e.effects=0;e.direct=0;e.look=0;e.texture=FC_TEXTURE_4X_SHARP;e.mode=0;
        e.details=FC_LOOK_DYNAMIC;
        e.speech=100;e.limiter=0;
    }
    /* Invalid selections must prevent all writes, even preceding records. */
    fault_once=1;fault_phase="after-write";
    assert(fc_profile_write_preferences(&s,(fc_profile_preferences){
        .save_audio=1,.effects=1,.music=2,.save_upscaling=1,.texture=FC_TEXTURE_DIRECT
    })==FC_PROFILE_INVALID);
    assert(fault_phase);
    fault_phase=NULL;
    /* A destination that cannot be backed up must fail before any write. */
    path(file,&s,"display.fcp");raw_write(file,"short",5);
    fault_phase="after-write";
    assert(fc_profile_write_preferences(&s,e)==FC_PROFILE_CORRUPT);
    /* A main-menu audio edit includes the unchanged display choices. */
    fc_profile_preferences volume={
        .save_audio=1,.effects=70,.music=prior[2][37],
        .save_display=1,.mode=prior[display][36],.scale=prior[display][37],.bars=prior[display][38]
    };
    assert(volume.effects!=prior[2][36]);
    assert(fc_profile_write_preferences(&s,volume)==FC_PROFILE_CORRUPT);
    assert(fault_phase && !s.unrecovered); /* Neither attempt reached the first write. */
    fault_phase=NULL;
    char aside[8192];path(aside,store,"previous-display.fcp");
#ifdef _WIN32
    wchar_t from[8192],to[8192];
    assert(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,file,-1,from,8192));
    assert(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,aside,-1,to,8192));
    assert(MoveFileW(from,to));
#else
    assert(!rename(file,aside));
#endif
    for(unsigned i=0;i<display;i++){
        path(file,&s,names[i]);raw_read(file,current);
        assert(!memcmp(prior[i],current,sizeof current));
    }
    assert(fc_profile_write_preferences(&s,volume)==FC_PROFILE_OK);
    for(unsigned i=0;i<count;i++){
        path(file,&s,names[i]);raw_read(file,current);
        if(i==2)assert(current[36]==volume.effects && current[37]==volume.music);
        else if(i==display)assert(!memcmp(prior[i]+36,current+36,3));
        else assert(!memcmp(prior[i],current,sizeof current));
    }
    FILE *old=open_utf8(aside,"rb");
    assert(old && fread(current,1,sizeof current,old)==5 && !memcmp(current,"short",5) && !fclose(old));
    puts("PASS audio-only change with a short display file, unchanged records and retry after moving it aside");
    printf("PASS %u preference write failures, exact rollback, incomplete recovery warning, retry and preflight\n",8u*count);
}
static void crash_child(fc_profile_store *s,const char *phase) {
#ifdef _WIN32
    (void)s;
    wchar_t exe[4096],cmd[8192];assert(GetModuleFileNameW(NULL,exe,4096));
    wchar_t widephase[64];assert(MultiByteToWideChar(CP_UTF8,0,phase,-1,widephase,64));
    assert(swprintf(cmd,8192,L"\"%ls\" --crash %ls",exe,widephase)>0);
    STARTUPINFOW si;PROCESS_INFORMATION pi;memset(&si,0,sizeof si);si.cb=sizeof si;
    assert(CreateProcessW(exe,cmd,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi));
    assert(WaitForSingleObject(pi.hProcess,10000)==WAIT_OBJECT_0);
    DWORD code;assert(GetExitCodeProcess(pi.hProcess,&code) && code==91);
    CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
#else
    pid_t pid=fork();assert(pid>=0);
    if(!pid) {uint8_t p[68];fill(p,99);fault_phase=phase;crash_now=1;fc_profile_save(s,1,p,1);_Exit(92);}
    int code;assert(waitpid(pid,&code,0)==pid);assert(WIFEXITED(code)&&WEXITSTATUS(code)==91);
#endif
}
static void check_menu_axis(int origin,int extent,int output,int units) {
    /* Try every displayed pixel using both window coordinates and
       fractional points on a 2x display. No dead seam at a rounded edge. */
    for(int p=0;p<extent;p++){
        int i=fc_menu_cell(p+origin,output,output,origin,extent,units);
        assert(i>=0 && i<units);
        assert(fc_menu_edge(i,units,extent)<=p && p<fc_menu_edge(i+1,units,extent));
        if(!(output%2))
            assert(fc_menu_cell((p+origin)*0.5,output/2,output,origin,extent,units)==i);
    }
    if(extent>0){
        assert(fc_menu_cell(origin-1,output,output,origin,extent,units)<0);
        assert(fc_menu_cell(origin+extent,output,output,origin,extent,units)==units);
    }
}
static void classic_scaling(void) {
    /* Integer may add borders but must never force a crop below 1x. */
    const struct { int w,h,iw,ih,fw,fh; } sizes[]={
        {3840,2160,2560,1920,2880,2160},
        {1901,1001,1280,960,1334,1001},
        {800,1280,640,480,800,600},
        {1920,1080,1280,960,1440,1080},
        {1440,1080,1280,960,1440,1080},
        {1280,960,1280,960,1280,960},
        {1024,768,640,480,1024,768},
        {640,480,640,480,640,480},
        {639,480,639,479,639,479},
        {640,479,638,479,638,479},
        {600,400,533,400,533,400},
        {0,0,0,0,0,0}
    };
    for(size_t i=0;i<sizeof sizes/sizeof sizes[0];i++){
        FcDisplayPixels integer=fc_classic_fit(sizes[i].w,sizes[i].h,1);
        FcDisplayPixels fit=fc_classic_fit(sizes[i].w,sizes[i].h,0);
        assert(integer.w==sizes[i].iw && integer.h==sizes[i].ih);
        assert(fit.w==sizes[i].fw && fit.h==sizes[i].fh);
        FcMenuView menu=fc_menu_view(sizes[i].w,sizes[i].h);
        assert(menu.x==(sizes[i].w-fit.w)/2 && menu.y==(sizes[i].h-fit.h)/2);
        assert(menu.w==fit.w && menu.h==fit.h);
        for(int scale=1;scale<=2;scale++){
            check_menu_axis(menu.x,menu.w,sizes[i].w,640*scale);
            check_menu_axis(menu.y,menu.h,sizes[i].h,480*scale);
        }
    }
}
static void display_choices(const fc_profile_store *store) {
    /* Index by the saved bytes, independent of the menu declaration. */
    const int heights[]={960,720,1080,2160};
    const int widths[][3]={{1280,1280,1280},{960,1280,1152},
                          {1440,1920,1728},{2880,3840,3456}};
    int h=0,aspect=0;
    assert(fc_profile_scene(store,&h,&aspect,0)==FC_PROFILE_EMPTY);
    for(int a=0;a<3;a++)for(int n=0;n<4;n++){
        assert(fc_profile_scene(store,&n,&a,1)==FC_PROFILE_OK);
        assert(fc_profile_scene(store,&h,&aspect,0)==FC_PROFILE_OK && h==n && aspect==a);
        assert(fc_display_aspect(h,aspect)==(n?a:0));
        FcDisplayPixels window=fc_window_target(h,aspect);
        FcDisplayPixels scene=fc_hd_target(h,aspect);
        assert(window.w==widths[n][a] && window.h==heights[n]);
        assert(scene.w==(n?window.w:0) && scene.h==(n?window.h:0));
    }
    const int invalid[][2]={{-1,1},{4,0},{1,-1},{0,3},{255,255}};
    for(unsigned i=0;i<sizeof invalid/sizeof invalid[0];i++){
        h=invalid[i][0];aspect=invalid[i][1];
        assert(fc_profile_scene(store,&h,&aspect,1)==FC_PROFILE_INVALID);
        FcDisplayPixels scene=fc_hd_target(h,aspect);
        assert(!scene.w && !scene.h);
    }
    assert(fc_profile_scene(store,&h,&aspect,0)==FC_PROFILE_OK && h==3 && aspect==2);

    char file[8192];path(file,store,"scene.fcp");
    uint8_t record[104],bad[104];
    raw_read(file,record);
    for(unsigned i=0;i<2;i++){
        memcpy(bad,record,sizeof bad);
        bad[36+i]++;
        checksum(bad);
        raw_write(file,bad,sizeof bad);
        h=2;aspect=1;
        assert(fc_profile_scene(store,&h,&aspect,0)==FC_PROFILE_UNSUPPORTED);
        assert(h==2 && aspect==1);
    }
    raw_write(file,record,sizeof record);
}

/* Each run has its own executable-local folder and starts at serial 1. */
static void occupied_path(char out[8192],const fc_profile_store *store,unsigned id){
    char name[96];
#ifdef _WIN32
    int n=snprintf(name,sizeof name,".%08x",(unsigned)GetCurrentProcessId()^id);
#else
    int n=snprintf(name,sizeof name,".slot-01.fcp.tmp-%lu-%u",(unsigned long)getpid(),id);
#endif
    assert(n>0 && n<(int)sizeof name);
    path(out,store,name);
}
static int occupied_siblings(void){
    fc_profile_store store;
    assert(fc_profile_init(&store)==FC_PROFILE_OK);
#ifdef _WIN32
    wchar_t root[FC_PROFILE_PATH_BYTES];
    assert(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,store.directory,-1,root,FC_PROFILE_PATH_BYTES));
    assert(CreateDirectoryW(root,NULL));
#else
    assert(!mkdir(store.directory,0700));
#endif
    uint8_t sentinel[104]={42},copy[104],progress[68];
    char file[8192];
    for(unsigned i=1;i<=64;++i){
        occupied_path(file,&store,i);
        raw_write(file,sentinel,sizeof sentinel);
    }
    fill(progress,1);
    fc_profile_data slot;
    assert(fc_profile_save(&store,1,progress,0)==FC_PROFILE_IO);
    assert(fc_profile_load(&store,1,&slot)==FC_PROFILE_EMPTY);
    assert(fc_profile_save(&store,1,progress,0)==FC_PROFILE_OK);
    assert(fc_profile_load(&store,1,&slot)==FC_PROFILE_OK && !memcmp(slot.progress,progress,sizeof progress));
    for(unsigned i=1;i<=64;++i){
        occupied_path(file,&store,i);
        raw_read(file,copy);
        assert(!memcmp(copy,sentinel,sizeof sentinel));
    }
    puts("PASS 64 occupied temporary names, no partial slot and next save succeeds");
    return 0;
}

int main(int argc,char **argv) {
    fc_test_profile_fault(fc_profile_test_fault);
    check_file_crc();
    if(argc==2 && !strcmp(argv[1],"--occupied"))return occupied_siblings();
    fc_profile_store store;
#ifdef _WIN32
    if(argc==2 && !strcmp(argv[1],"--long"))return long_profile();
#endif
    if(argc==3 && !strcmp(argv[1],"--crash")) {
        assert(fc_profile_init(&store)==FC_PROFILE_OK);uint8_t p[68];fill(p,99);
        fault_phase=argv[2];crash_now=1;fc_profile_save(&store,1,p,1);return 92;
    }
    assert(argc==1);
#ifdef _WIN32
    _mkdir("foreign-working-directory");assert(!_chdir("foreign-working-directory"));
#else
    assert(!mkdir("foreign-working-directory",0700));assert(!chdir("foreign-working-directory"));
#endif
    const char sentinel[]="ORIGINAL SAVE MUST STAY EXACT\r\n\032";
    raw_write("save.cfg",sentinel,sizeof sentinel);
    assert(fc_profile_init(&store)==FC_PROFILE_OK);
    assert(strstr(store.directory,"OpenFCEngine-profile"));assert(!strstr(store.directory,"foreign-working-directory"));
#ifdef _WIN32
    /* Optional identity probe: launch from app-é in a UTF-8 Wine locale.
     * The ordinary ASCII fixture remains independent of Wine's locale map. */
    if(getenv("FC_PROFILE_EXPECT_UTF8")) assert(strstr(store.directory,"app-\xc3\xa9"));
#endif
    fc_profile_data value;rejected(&store,1,FC_PROFILE_EMPTY);
    int fs=7,sc=8,ba=9;
    assert(fc_profile_read_display(&store,&fs,&sc,&ba)==FC_PROFILE_EMPTY);assert(fs==7&&sc==8&&ba==9);
    uint8_t p[68];fill(p,0);
    assert(fc_profile_save(&store,0,p,0)==FC_PROFILE_INVALID);
    assert(fc_profile_save(&store,21,p,0)==FC_PROFILE_INVALID);
    for(unsigned slot=1;slot<=20;slot++) {
        fill(p,slot);assert(fc_profile_progress_supported(p));
        assert(fc_profile_save(&store,slot,p,0)==FC_PROFILE_OK);
        assert(fc_profile_load(&store,slot,&value)==FC_PROFILE_OK);
        assert(value.slot==slot && value.saved_utc>0 && !memcmp(value.progress,p,68));
        assert(strstr(value.label,"Slot ") && strstr(value.label,"UTC"));
        assert(fc_profile_save(&store,slot,p,0)==FC_PROFILE_EXISTS);
    }
    puts("PASS 20 slots, opaque byte roundtrip, generated labels, overwrite guard");
    char slotfile[8192];path(slotfile,&store,"slot-01.fcp");
    uint8_t original[104],bad[105];raw_read(slotfile,original);
    const unsigned invalid[][2]={{0,6},{1,8},{2,9},{3,2},{7,11},{13,10},{19,0},{19,3},{20,4},{21,4},{22,4},{24,17},{26,37},{36,2}};
    for(unsigned i=0;i<sizeof invalid/sizeof invalid[0];i++) {
        fill(p,1);p[invalid[i][0]]=(uint8_t)invalid[i][1];assert(!fc_profile_progress_supported(p));
        assert(fc_profile_save(&store,1,p,1)==FC_PROFILE_UNSUPPORTED);
        uint8_t current[104];raw_read(slotfile,current);assert(!memcmp(current,original,104));
    }
    puts("PASS invalid frontend indices, sentinels, player counts, options and weapon IDs rejected before any slot write");
    for(size_t n=0;n<104;n++) {raw_write(slotfile,original,n);rejected(&store,1,FC_PROFILE_CORRUPT);}
    memcpy(bad,original,104);bad[104]=0;raw_write(slotfile,bad,105);rejected(&store,1,FC_PROFILE_CORRUPT);
    for(unsigned byte=0;byte<104;byte++) for(unsigned bit=0;bit<8;bit++) {
        memcpy(bad,original,104);bad[byte]^=(uint8_t)(1u<<bit);raw_write(slotfile,bad,104);rejected(&store,1,FC_PROFILE_CORRUPT);
    }
    for(unsigned offset=8;offset<=16;offset+=4) {
        memcpy(bad,original,104);bad[offset]=99;checksum(bad);raw_write(slotfile,bad,104);rejected(&store,1,FC_PROFILE_UNSUPPORTED);
    }
    memcpy(bad,original,104);bad[20]=2;checksum(bad);raw_write(slotfile,bad,104);rejected(&store,1,FC_PROFILE_CORRUPT);
    memcpy(bad,original,104);bad[39]=2;checksum(bad);raw_write(slotfile,bad,104);rejected(&store,1,FC_PROFILE_UNSUPPORTED);
    raw_write(slotfile,original,104);
    puts("PASS truncations, trailing bytes, every single-bit corruption, version/kind/schema/slot checks; failed loads preserve output");
    fill(p,42);
    const char *phases[]={"after-write","after-flush","before-replace"};
    for(unsigned i=0;i<3;i++) {
        fault_phase=phases[i];assert(fc_profile_save(&store,1,p,1)==FC_PROFILE_IO);fault_phase=NULL;
        uint8_t current[104];raw_read(slotfile,current);assert(!memcmp(current,original,104));
        crash_child(&store,phases[i]);raw_read(slotfile,current);assert(!memcmp(current,original,104));
        assert(fc_profile_load(&store,1,&value)==FC_PROFILE_OK);
    }
    crash_child(&store,"after-replace");assert(fc_profile_load(&store,1,&value)==FC_PROFILE_OK);fill(p,99);assert(!memcmp(value.progress,p,68));
    assert(fc_profile_save(&store,1,p,1)==FC_PROFILE_OK);
    puts("PASS failed and abruptly terminated saves preserve old slot before commit; interrupted post-commit slot is complete and loadable");
    for(int f=0;f<=FC_BORDERLESS;f++) for(int s=0;s<=4;s++) for(int b=0;b<=1;b++) {
        assert(fc_profile_write_display(&store,f,s,b)==FC_PROFILE_OK);
        assert(fc_profile_read_display(&store,&fs,&sc,&ba)==FC_PROFILE_OK);assert(fs==f&&sc==s&&ba==b);
    }
    assert(fc_profile_write_display(&store,3,0,0)==FC_PROFILE_INVALID);
    assert(fc_profile_write_display(&store,0,5,0)==FC_PROFILE_INVALID);
    assert(fc_profile_write_display(&store,0,0,-1)==FC_PROFILE_INVALID);
    char displayfile[8192];path(displayfile,&store,"display.fcp");uint8_t display[104];raw_read(displayfile,display);
    memcpy(bad,display,104);bad[40]^=1;raw_write(displayfile,bad,104);fs=7;sc=8;ba=9;
    assert(fc_profile_read_display(&store,&fs,&sc,&ba)==FC_PROFILE_CORRUPT);assert(fs==7&&sc==8&&ba==9);
    raw_write(displayfile,display,104);assert(fc_profile_load(&store,1,&value)==FC_PROFILE_OK);
    int fx=-1,music=-1;
    assert(fc_profile_read_audio(&store,&fx,&music)==FC_PROFILE_EMPTY);
    assert(fc_profile_write_audio(&store,0,127)==FC_PROFILE_OK);
    assert(fc_profile_write_audio(&store,128,63)==FC_PROFILE_INVALID);
    assert(fc_profile_write_audio(&store,63,-1)==FC_PROFILE_INVALID);
    assert(fc_profile_read_audio(&store,&fx,&music)==FC_PROFILE_OK && fx==0 && music==127);
    int speech=100,limiter=0;
    assert(fc_profile_mix(&store,&speech,&limiter,0)==FC_PROFILE_EMPTY && speech==100 && !limiter);
    assert(fc_profile_mix(&store,&(int){201},&limiter,1)==FC_PROFILE_INVALID);
    assert(fc_profile_mix(&store,&(int){-1},&limiter,1)==FC_PROFILE_INVALID);
    assert(fc_profile_mix(&store,&speech,&(int){2},1)==FC_PROFILE_INVALID);
    assert(fc_profile_mix(&store,&(int){200},&(int){1},1)==FC_PROFILE_OK);
    assert(fc_profile_mix(&store,&speech,&limiter,0)==FC_PROFILE_OK && speech==200 && limiter==1);
    assert(fc_profile_mix(&store,&(int){0},&(int){0},1)==FC_PROFILE_OK);
    assert(fc_profile_mix(&store,&speech,&limiter,0)==FC_PROFILE_OK && !speech && !limiter);
    char mixfile[8192]; path(mixfile,&store,"mix.fcp");
    raw_write(mixfile,display,104);
    assert(fc_profile_mix(&store,&speech,&limiter,0)==FC_PROFILE_UNSUPPORTED && !speech && !limiter);
    assert(fc_profile_read_audio(&store,&fx,&music)==FC_PROFILE_OK && fx==0 && music==127);
    char soundfile[8192]; path(soundfile,&store,"audio.fcp");
    raw_write(soundfile,display,104);
    assert(fc_profile_read_audio(&store,&fx,&music)!=FC_PROFILE_OK && fx==0 && music==127);
    assert(fc_profile_read_display(&store,&fs,&sc,&ba)==FC_PROFILE_OK);
    puts("PASS independent audio record and bounds");
    fc_window_rect pos={-2000,-45,1600,900,1920,1080},loaded={0};
    assert(fc_profile_window(&store,&loaded,0)==FC_PROFILE_EMPTY);
    assert(fc_profile_window(&store,&pos,1)==FC_PROFILE_OK);
    assert(fc_profile_window(&store,&loaded,0)==FC_PROFILE_OK);
    assert(loaded.x==-2000 && loaded.y==-45 && loaded.w==1600 && loaded.h==900 &&
           loaded.requested_w==1920 && loaded.requested_h==1080);
    pos.w=0;
    assert(fc_profile_window(&store,&pos,1)==FC_PROFILE_INVALID);
    assert(fc_profile_window(&store,&loaded,0)==FC_PROFILE_OK && loaded.w==1600);
    puts("PASS window bounds and display modes");
    int look=3,controller=0;
    assert(fc_profile_presentation(&store,&look,&controller,0)==FC_PROFILE_EMPTY);
    for(int k=0;k<32;k++){
        look=k;controller=k&1;
        assert(fc_profile_presentation(&store,&look,&controller,1)==FC_PROFILE_OK);
        look=controller=-1;
        assert(fc_profile_presentation(&store,&look,&controller,0)==FC_PROFILE_OK);
        assert(look==k && controller==(k&1));
    }
    look=32;assert(fc_profile_presentation(&store,&look,&controller,1)==FC_PROFILE_INVALID);
    char appearance[8192]; path(appearance,&store,"presentation.fcp");
    raw_write(appearance,display,104);
    assert(fc_profile_presentation(&store,&look,&controller,0)==FC_PROFILE_UNSUPPORTED && look==32);
    puts("PASS independent presentation and controller preference bounds");
    int recording=1;
    assert(fc_profile_recording(&store,&recording,0)==FC_PROFILE_EMPTY);
    assert(fc_profile_recording(&store,&recording,1)==FC_PROFILE_OK);
    recording=4;
    assert(fc_profile_recording(&store,&recording,1)==FC_PROFILE_INVALID);
    assert(fc_profile_recording(&store,&recording,0)==FC_PROFILE_OK && recording==1);
    recording=FC_RECORD_ASK;
    assert(fc_profile_recording(&store,&recording,1)==FC_PROFILE_OK);
    recording=FC_RECORD_OFF;
    assert(fc_profile_recording(&store,&recording,0)==FC_PROFILE_OK && recording==FC_RECORD_ASK);
    recording=FC_RECORD_ALWAYS;
    assert(fc_profile_recording(&store,&recording,1)==FC_PROFILE_OK);
    int direct=-1;
    fc_pad_layout mapping={{0,1,2,3,4,5,6,7,8,9,255,255},25,FC_STICK_CLASSIC,FC_STICK_OFF},copy;
    assert(fc_profile_controller(&store,&direct,&mapping,0)==FC_PROFILE_EMPTY && direct==-1);
    assert(fc_profile_controller(&store,&direct,&mapping,1)==FC_PROFILE_INVALID);
    mapping.binding[1]=5;mapping.binding[5]=1;mapping.deadzone=35;
    for(int k=0;k<2;k++){
        direct=k;
        assert(fc_profile_controller(&store,&direct,&mapping,1)==FC_PROFILE_OK);
        direct=2;
        assert(fc_profile_controller(&store,&direct,&mapping,1)==FC_PROFILE_INVALID);
        assert(fc_profile_controller(&store,&direct,&copy,0)==FC_PROFILE_OK && direct==k);
        assert(!memcmp(&copy,&mapping,sizeof copy) && fc_pad_report_chord(&copy));
    }
    char method[8192]; path(method,&store,"controller.fcp");
    uint8_t saved_map[104];
    raw_read(method,saved_map);
    assert(saved_map[16]==12 && !memcmp(saved_map+38,mapping.binding,10));
    copy.binding[0]=copy.binding[1];
    assert(fc_profile_controller(&store,&direct,&copy,1)==FC_PROFILE_INVALID);
    raw_read(method,bad);
    assert(!memcmp(saved_map,bad,104));
    for(unsigned i=36;i<48;i++){
        memcpy(bad,saved_map,104);
        bad[i]=255;checksum(bad);raw_write(method,bad,104);
        assert(fc_profile_controller(&store,&direct,&mapping,0)==FC_PROFILE_UNSUPPORTED);
        assert(direct==1 && mapping.deadzone==35 && mapping.binding[1]==5);
    }
    memcpy(bad,saved_map,104);bad[16]=1;memset(bad+37,0,67);checksum(bad);raw_write(method,bad,104);
    assert(fc_profile_controller(&store,&direct,&copy,0)==FC_PROFILE_OK && direct==1);
    assert(copy.deadzone==25 && copy.binding[1]==1 && fc_pad_report_chord(&copy));
    assert(copy.left_stick==FC_STICK_CLASSIC && copy.right_stick==FC_STICK_OFF);
    controller_clicks(&store,method);
    controller_unbound(&store,method);
    controller_sticks(&store,method);
    controller_presets(&store,method);
    raw_write(method,display,104);
    assert(fc_profile_controller(&store,&direct,&mapping,0)==FC_PROFILE_UNSUPPORTED && direct==1);
    assert(fc_profile_recording(&store,&recording,0)==FC_PROFILE_OK && recording==1);
    puts("PASS independent controller method, layout, dead zone and invalid record fallback");
    classic_scaling();
    display_choices(&store);
    puts("PASS independent graphics policy and bounds");
    fc_profile_store developer;
    assert(fc_profile_init_development(&developer)==FC_PROFILE_OK);
    assert(fc_profile_load(&developer,1,&value)==FC_PROFILE_EMPTY);
    assert(fc_profile_save(&developer,1,p,0)==FC_PROFILE_OK);
    assert(fc_profile_load(&store,1,&value)==FC_PROFILE_OK);
    puts("PASS separate developer profile and recorder setting");
    previous_folder(&store,"OpenFCEngine-profile","OpenFC-preview-profile",fc_profile_init);
    previous_folder(&developer,"OpenFCEngine-developer-profile","OpenFC-developer-profile",fc_profile_init_development);
    puts("PASS both legacy profiles remain usable, new folders never mix with old slots");
    upscaling(&store);
    hd_details(&store);
    cameras(&store);
    preferences(&store);
    competing_create(&store);
    puts("PASS all 30 display combinations, invalid settings, corrupt display output isolation and progress/preferences separation");
#ifndef _WIN32
    char foreign[8192],slot2[8192];assert(getcwd(foreign,sizeof foreign));strcat(foreign,"/save.cfg");
    path(slot2,&store,"slot-02.fcp");assert(!unlink(slot2));assert(!symlink(foreign,slot2));
    rejected(&store,2,FC_PROFILE_INVALID);assert(fc_profile_save(&store,2,p,1)==FC_PROFILE_INVALID);assert(!unlink(slot2));
    char slot3[8192];
    uint8_t before[104],after[104];
    path(slot3,&store,"slot-03.fcp");
    raw_read(slot3,before);
    assert(!chmod(store.directory,0500));
    /* A privileged test process can still write to a read-only directory.
       Exercise the same refusal before replacement in that case. */
    if(!access(store.directory,W_OK))fault_phase="before-replace";
    assert(fc_profile_save(&store,3,p,1)==FC_PROFILE_IO);
    fault_phase=NULL;
    assert(!chmod(store.directory,0700));
    raw_read(slot3,after);
    assert(!memcmp(before,after,sizeof before));
    assert(fc_profile_load(&store,3,&value)==FC_PROFILE_OK);
    char real[8192];assert(snprintf(real,sizeof real,"%s-real",store.directory)<(int)sizeof real);
    assert(!rename(store.directory,real));assert(!symlink("foreign-working-directory",store.directory));
    fc_profile_store unsafe;assert(fc_profile_init(&unsafe)==FC_PROFILE_INVALID);rejected(&store,1,FC_PROFILE_INVALID);
    assert(!unlink(store.directory));assert(!rename(real,store.directory));
    puts("PASS symlink slot/root isolation and old-record preservation after a refused write");
#endif
    FILE *f=open_utf8("save.cfg","rb");assert(f);char check[sizeof sentinel];assert(fread(check,1,sizeof check,f)==sizeof check);assert(fgetc(f)==EOF);fclose(f);assert(!memcmp(check,sentinel,sizeof sentinel));
    puts("PASS executable-local directory ignores cwd and leaves original save.cfg sentinel untouched");
    printf("profile_test: all checks passed; directory=%s\n",store.directory);return 0;
}
