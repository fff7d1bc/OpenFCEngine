#ifndef FC_WIN_OUTPUT_H
#define FC_WIN_OUTPUT_H
#include <windows.h>
#include <string.h>
#include <wchar.h>

/* Same cwd bound as desktop startup, plus a generated relative name and
   room for the longest prefix. Keep the names in logs and tapes relative. */
enum { FC_OUTPUT_CWD_CAP=4096, FC_OUTPUT_CAP=FC_OUTPUT_CWD_CAP+MAX_PATH+8 };

int fc_output_join(const wchar_t *cwd,const char *relative,wchar_t out[FC_OUTPUT_CAP]);

static inline int fc_output_path(const char *relative,wchar_t out[FC_OUTPUT_CAP]){
    wchar_t cwd[FC_OUTPUT_CWD_CAP];
    DWORD n=GetCurrentDirectoryW(FC_OUTPUT_CWD_CAP,cwd);
    return n && n<FC_OUTPUT_CWD_CAP && fc_output_join(cwd,relative,out);
}
#endif
