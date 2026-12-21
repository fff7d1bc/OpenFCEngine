#ifndef FC_WIN_OUTPUT_H
#define FC_WIN_OUTPUT_H
#include <windows.h>
#include <string.h>
#include <wchar.h>

/* Same cwd bound as desktop startup, plus a generated relative name and
   room for the longest prefix. Keep the names in logs and tapes relative. */
enum { FC_OUTPUT_CWD_CAP=4096, FC_OUTPUT_CAP=FC_OUTPUT_CWD_CAP+MAX_PATH+8 };

static inline int fc_output_join(const wchar_t *cwd,const char *relative,wchar_t out[FC_OUTPUT_CAP]){
    if(!cwd || !*cwd || !relative || !*relative)return 0;
    size_t base=wcslen(cwd),length=strlen(relative);
    if(base>=FC_OUTPUT_CWD_CAP || length>=MAX_PATH)return 0;
    int separator=cwd[base-1]!=L'\\';
    const wchar_t *prefix=L"";
    /* Directory creation needs room for an additional 8.3 child. Win32
       already supplied an absolute cwd with native separators. */
    if(base+separator+length>=MAX_PATH-12 && wcsncmp(cwd,L"\\\\?\\",4)){
        if(!wcsncmp(cwd,L"\\\\",2)){
            prefix=L"\\\\?\\UNC\\";
            cwd+=2;
        }else prefix=L"\\\\?\\";
    }
    wcscpy(out,prefix);
    wcscat(out,cwd);
    size_t pos=wcslen(out);
    if(separator)out[pos++]=L'\\';

    /* Only the engine's generated ASCII components. No absolute paths,
       dot components or separators that extended paths would reinterpret. */
    size_t part=0;
    for(size_t i=0;i<length;i++){
        char c=relative[i];
        if(c=='/'){
            if(!part || relative[i-1]=='.')return 0;
            part=0;
            out[pos++]=L'\\';
        }else{
            if(!((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
                 c=='-' || c=='_' || (c=='.' && part)) || ++part>255)return 0;
            out[pos++]=(wchar_t)c;
        }
    }
    out[pos]=0;
    return part && relative[length-1]!='.';
}

static inline int fc_output_path(const char *relative,wchar_t out[FC_OUTPUT_CAP]){
    wchar_t cwd[FC_OUTPUT_CWD_CAP];
    DWORD n=GetCurrentDirectoryW(FC_OUTPUT_CWD_CAP,cwd);
    return n && n<FC_OUTPUT_CWD_CAP && fc_output_join(cwd,relative,out);
}
#endif
