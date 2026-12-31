/* Use SDL's macro so each platform gets its CRT startup and teardown hooks. */
#include <SDL3/SDL_thread.h>
_Static_assert(SDL_THREAD_COMPLETE==3,"worker completion state");

SDL_Thread *fc_start_thread(SDL_ThreadFunction run,const char *name,void *data){
    /* SDL_CreateThread can launch even if setting userdata failed. Rust
       transfers ownership on success, so never start a job without its data. */
    SDL_PropertiesID props=SDL_CreateProperties();
    if(!props)return NULL;
    SDL_Thread *thread=NULL;
    if(SDL_SetPointerProperty(props,SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER,(void *)run) &&
       SDL_SetStringProperty(props,SDL_PROP_THREAD_CREATE_NAME_STRING,name) &&
       SDL_SetPointerProperty(props,SDL_PROP_THREAD_CREATE_USERDATA_POINTER,data))
        thread=SDL_CreateThreadWithProperties(props);
    SDL_DestroyProperties(props);
    return thread;
}
