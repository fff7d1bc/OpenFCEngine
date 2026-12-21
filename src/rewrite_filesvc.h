#ifndef FC_REWRITE_FILESVC_H
#define FC_REWRITE_FILESVC_H
#include <stdint.h>

void fc_guest_filehandle(void);
void fc_guest_filemaperror(void);
void fc_guest_fileerrno(void);
void fc_guest_filedoserror(void);
void fc_guest_fileseek(void);
void fc_guest_fileseekunlocked(void);
void fc_guest_fileseek64(void);
void fc_guest_fileseek64unlocked(void);
void fc_guest_filetell(void);
void fc_guest_filetellunlocked(void);
void fc_guest_filemove(void);
void fc_guest_filemoveunlocked(void);
void fc_guest_fileflush(void);
void fc_guest_filesetpos(void);
void fc_guest_filegetpos(void);
void fc_guest_filemove64(void);
void fc_guest_filemove64unlocked(void);
void fc_guest_filetell64(void);
void fc_guest_filetell64unlocked(void);
void fc_guest_resume_filetell64unlocked_0(void);
void fc_guest_readbytes(void);
void fc_guest_readbytesunlocked(void);
void fc_guest_resume_readbytesunlocked_0(void);
void fc_guest_resume_readbytesunlocked_1(void);
void fc_guest_resume_readbytesunlocked_2(void);
void fc_guest_resume_readbytesunlocked_3(void);
void fc_guest_readfill(void);
void fc_guest_readbuffer(void);
void fc_guest_readline(void);
void fc_guest_readitems(void);
void fc_guest_readitemsunlocked(void);

#endif
