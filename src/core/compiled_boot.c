/* Construct all startup state in C. The original executable supplies
   menu sound samples only, read as data at launch. */
#include <stdio.h>
#include <string.h>
#include "platform/game_memory.h"
#include "audio/menu_sound_layout.h"
#include "core/startup/native_initial_values.h"

#define LENGTH(a) (sizeof(a) / sizeof((a)[0]))
_Static_assert(LENGTH(data_reads)==9, "incomplete menu audio");
_Static_assert(sizeof initial_data==19347, "invalid sample buffer");
#include "audio/menu_audio.h"

static int data_ready;
FcAudioStatus fc_read_installed_data(FILE *file, const char **digest) {
    data_ready=0;
    *digest=NULL;
    long length;
    if (setvbuf(file,NULL,_IONBF,0) || fseek(file,0,SEEK_END) ||
        (length=ftell(file))<0) return FC_AUDIO_UNREADABLE;
    if (length!=FC_MENU_SOURCE_SIZE) return FC_AUDIO_MISMATCH;
    unsigned offset=0;
    for (size_t i=0;i<LENGTH(data_reads);++i) {
        const unsigned n=data_reads[i].size;
        if (offset!=data_reads[i].offset || n>sizeof initial_data-offset)
            return FC_AUDIO_CHECK_FAILED;
        if (fseek(file,data_reads[i].source,SEEK_SET) ||
            fread(initial_data+offset,1,n,file)!=n) return FC_AUDIO_UNREADABLE;
        offset+=n;
    }
    if (offset!=sizeof initial_data) return FC_AUDIO_CHECK_FAILED;
    FcAudioStatus result=fc_check_menu_samples(initial_data,offset,FC_MENU_SHA256);
    if (result!=FC_AUDIO_READY) return result;
    data_ready=1;
    *digest=FC_MENU_SHA256;
    return FC_AUDIO_READY;
}

int fc_ui_sound(const uint8_t *samples, unsigned length);

int fc_menu_effect(unsigned id, unsigned *length) {
    if (!data_ready) return -1;
    if (id < 154 || id > 162) return -1;
    unsigned n = id-154;
    *length = data_reads[n].size;
    return fc_ui_sound(initial_data+data_reads[n].offset, *length);
}

int fc_compiled_boot(void) {
    if (!data_ready) return 0;
    void *world=fc_game_storage_begin();
    if (!world) return 0;
    fc_initial_values(world);
    fprintf(stderr,"engine init=compiled-v1 digest=%s imports=0\n",FC_STARTUP_ID);
    return 1;
}
