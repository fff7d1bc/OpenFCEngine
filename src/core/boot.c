/* Use SDL's platform entry point. The Rust application owns the session. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "app_title.h"

int fc_game_main(int argc, char **argv, const char *title);

int main(int argc, char **argv) {
    setbuf(stderr, NULL);
    return fc_game_main(argc, argv, FC_PC_APP_BUILD_TITLE);
}

_Noreturn void fc_player_fatal(const char *format,...) {
    va_list args;
    va_start(args,format);
    fputs("Fatal player error: ",stderr);
    vfprintf(stderr,format,args);
    va_end(args);
    fputc('\n',stderr);
    fflush(stderr);
    abort();
}
