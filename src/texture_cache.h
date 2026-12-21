#ifndef FC_TEXTURE_CACHE_H
#define FC_TEXTURE_CACHE_H

#include <stdint.h>

/* One optional per-user cache on the renderer thread. A null identity
   disables disk access for probes and replays. Opening it is lazy. */
void fc_texture_cache_begin(const char *binary);
void fc_texture_cache_end(void);

/* Called only during mission preparation and held comparisons. For 2x and
   4x, always fill the output square. Return 1 for a verified cache hit. */
int fc_texture_cache_enlarge(uint16_t *dst,const uint16_t *source,
                             const uint8_t *indices,const uint8_t *neutral,int mode);

#endif
