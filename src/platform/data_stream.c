/* Keep the C runtime's stream flags, seek constants and FILE together.
   These reads are unbuffered so adjacent executable bytes never enter the
   sample buffer. Success requires each requested range in full. */
#include <stdint.h>
#include <stdio.h>
#include <limits.h>

int64_t fc_unbuffered_length(FILE *file) {
    if(setvbuf(file,NULL,_IONBF,0) || fseek(file,0,SEEK_END))return -1;
    return ftell(file);
}

int fc_read_at(FILE *file,uint32_t offset,uint8_t *bytes,size_t size) {
#if LONG_MAX < UINT32_MAX
    if(offset>LONG_MAX)return 0;
#endif
    return !fseek(file,(long)offset,SEEK_SET) && fread(bytes,1,size,file)==size;
}
