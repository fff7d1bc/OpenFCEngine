/* Initialize data and host services for native Windows gameplay. The
   engine dispatches to compiled C, never to bytes read from the game. */
#include <stdio.h>
#include <string.h>
#include "win32hle.h"
#include "boot_data.h"
#include "core/startup/native_initial_values.h"

#define LENGTH(a) (sizeof(a) / sizeof((a)[0]))
_Static_assert(LENGTH(services)==200, "incomplete host services");
_Static_assert(LENGTH(effects)==9, "incomplete menu audio");

#include "audio/menu_audio.h"

/* Read only the nine raw PCM slices. Their combined digest authenticates
   the audio in resource order. The command window belongs to the engine. */
static int data_ready;
FcAudioStatus fc_read_installed_data(FILE *file, const char **digest) {
    data_ready=0;
    *digest=NULL;
    _Static_assert(LENGTH(data_reads)==9, "incomplete menu audio plan");
    _Static_assert(FC_PAUSE_OFFSET==0 && sizeof command_dialog==FC_DIALOG_SIZE,
                   "invalid command window");
    _Static_assert(sizeof initial_data==FC_DIALOG_SIZE+19347, "invalid sample buffer");
    /* A failed seek need not set ferror. Keep I/O failures separate from
       unsupported content, even on a stream with no error indicator. */
    long length;
    if (setvbuf(file,NULL,_IONBF,0) || fseek(file,0,SEEK_END) ||
        (length=ftell(file))<0) return FC_AUDIO_UNREADABLE;
    if (length!=FC_MENU_SOURCE_SIZE) return FC_AUDIO_MISMATCH;
    unsigned offset=FC_DIALOG_SIZE;
    for (size_t i=0;i<LENGTH(data_reads);++i) {
        const unsigned n=data_reads[i].size;
        if (offset!=data_reads[i].offset || offset!=effects[i].offset ||
            n!=effects[i].size || n>sizeof initial_data-offset)
            return FC_AUDIO_CHECK_FAILED;
        if (fseek(file,data_reads[i].source,SEEK_SET) ||
            fread(initial_data+offset,1,n,file)!=n) return FC_AUDIO_UNREADABLE;
        offset+=n;
    }
    if (offset!=sizeof initial_data) return FC_AUDIO_CHECK_FAILED;
    FcAudioStatus result=fc_check_menu_samples(initial_data+FC_DIALOG_SIZE,
                                               offset-FC_DIALOG_SIZE,FC_MENU_SHA256);
    if (result!=FC_AUDIO_READY) return result;
    memcpy(initial_data,command_dialog,sizeof command_dialog);
    data_ready=1;
    *digest=FC_MENU_SHA256;
    return FC_AUDIO_READY;
}

int fc_ui_sound(const uint8_t *samples, unsigned length);

int fc_menu_effect(unsigned id, unsigned *length) {
    if (!data_ready) return -1;
    if (id < 154 || id > 162) return -1;
    unsigned n = id-154;
    *length = effects[n].size;
    return fc_ui_sound(initial_data+effects[n].offset, *length);
}

int fc_compiled_boot(void) {
    if (!data_ready) return 0;
    /* Keep addresses stable for data pointers, callbacks and timers. */
    const uint32_t base = 0x400000, span = 0x122000;
    if (hle_vm_reserve(base,span)!=base) return 0;
    for (size_t i=0; i<LENGTH(startup_parts); ++i) {
        const unsigned va=startup_parts[i].va, offset=startup_parts[i].offset;
        const unsigned n=startup_parts[i].size;
        if (va<base || va-base>=span || n>span-(va-base) ||
            offset>=sizeof initial_data || n>sizeof initial_data-offset) return 0;
        memcpy(hle_ptr(va), initial_data+offset, n);
    }
    fc_initial_values(hle_ptr(base));
    if (hle_module_add("C:\\OpenFCEngine.exe",base,0x11a000,FC_DIALOG_SIZE,1)<0) return 0;
    for (size_t i=0; i<LENGTH(services); ++i) {
        /* Legacy-only imports still fail by name on use, as on PE boot.
           Resolve in the original order to keep synthetic addresses stable. */
        uint32_t addr=hle_resolve_or_stub(services[i].name);
        if (!addr) {
            fprintf(stderr,"missing host service %s\n",services[i].name);
            return 0;
        }
        MEM32(services[i].slot)=addr;
    }
    fprintf(stderr,"engine init=compiled-v1 digest=%s imports=%u\n",
            FC_STARTUP_ID, (unsigned)LENGTH(services));
    return 1;
}
