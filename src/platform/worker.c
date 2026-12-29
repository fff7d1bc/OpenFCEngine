/* SDL_CreateThread selects the platform's CRT startup and teardown hooks.
   All workers follow the same ABI, including in the standalone callers. */
#include <SDL3/SDL_thread.h>

SDL_Thread *fc_start_thread(SDL_ThreadFunction run,const char *name,void *data){
    return SDL_CreateThread(run,name,data);
}
