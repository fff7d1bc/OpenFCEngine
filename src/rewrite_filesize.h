#ifndef FC_REWRITE_FILESIZE_H
#define FC_REWRITE_FILESIZE_H
#include <stdint.h>

void fc_guest_stackprobe(void);
void fc_guest_fdresize(void);
void fc_guest_fdsetmode(void);

/* Called immediately after the forward clear. dst still points at
   the beginning of the zero block and count is in guest dwords. */
#ifndef FC_FILESIZE_CLEAR
#define FC_FILESIZE_CLEAR(dst,count) ((void)0)
#endif
#endif
