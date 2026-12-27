#include "archive_io.h"
#include "platform/game_files.h"

static FILE *archive;
static int closing;

uint32_t fc_archive_open(const char *requested) {
    fc_archive_close();
    archive=fc_game_open(requested);
    if (!archive) return 0;
    long length=fseek(archive,0,SEEK_END)==0?ftell(archive):-1;
    if ((uint64_t)length>UINT32_MAX || fseek(archive,0,SEEK_SET)) {
        fc_archive_close();
        return 0;
    }
    return (uint32_t)length;
}

int fc_archive_ready(void) {
    return archive && !closing;
}

uint32_t fc_archive_read(uint32_t offset,void *destination,uint32_t amount) {
    if (!archive || !amount) return 0;
    /* The original completion receives the actual count even when the
       seek fails. A short read is interpreted by the ring's EOF rules. */
    fseek(archive,(long)(int32_t)offset,SEEK_SET);
    return (uint32_t)fread(destination,1,amount,archive);
}

int fc_archive_begin_close(void) {
    closing=1;
    return archive!=NULL;
}

void fc_archive_close(void) {
    fc_game_close(archive);
    archive=NULL;
    closing=0;
}
