#ifndef FC_TEXTURE_SOURCE_H
#define FC_TEXTURE_SOURCE_H

#include <stddef.h>
#include <stdint.h>
#include "texture_mode.h"

/* The game thread owns the source pages. No pointers into the loader's
   scratch storage or the renderer survive a call. */
void fc_texture_enable(int enabled);
/* Borrow for a single synchronous preparation call on the game thread. */
void fc_texture_pages(fc_texture_page pages[FC_TEXTURE_SHEETS]);

/* Supply the 256 x 256 indices and the full 64-row palette, starting at
   row zero. Zero means use the indexed path. A changed serial fills out
   with 65536 original PC words. A null output only queries eligibility. */
uint64_t fc_texture_original(unsigned slot,uint32_t pixels_key,const uint8_t *indices,
                             const uint8_t *palette,uint64_t known,uint16_t *out);
#endif
