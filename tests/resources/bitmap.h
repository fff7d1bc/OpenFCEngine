#ifndef FC_RESOURCE_BITMAP_H
#define FC_RESOURCE_BITMAP_H

#include <stdint.h>

enum { PC_ATLAS_ERROR_TEXT=0x48af38, PC_ATLAS_ERROR_TITLE=0x48af4c };

/* The map menu reads these fields while the atlas owns both allocations. */
enum { BIO_RECORD_SIZE=44, BIO_SURFACE=12, BIO_WIDTH=24, BIO_HEIGHT=28 };

#endif
