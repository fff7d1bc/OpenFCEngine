#ifndef FC_MOVIE_H
#define FC_MOVIE_H

/* The decoder borrows the window's renderer through close. Sample and
   frame callbacks are synchronous and never retain the caller's buffers. */
struct SDL_Window;
struct SDL_Rect;
struct SDL_Renderer;
typedef struct FcMovie FcMovie;
typedef struct { struct SDL_Renderer *renderer; int width,height,rate; } FcMovieSource;
typedef struct { unsigned frames; int ended,error; } FcMovieFrame;
typedef int (*FcMovieSamples)(float *stereo,unsigned frames,float gain);
FcMovie *fc_movie_open(struct SDL_Window *window,const char *path,FcMovieSource *source);
FcMovieFrame fc_movie_start(FcMovie *movie,float gain,double lead_seconds,FcMovieSamples samples);
FcMovieFrame fc_movie_advance(FcMovie *movie,double seconds);
int fc_movie_paint(FcMovie *movie,const struct SDL_Rect *box,int standalone,const char *capture);
void fc_movie_close(FcMovie *movie);

/* Queue the first device period before handing the stream to the mixer. */
int fc_movie_audio_put(const float *stereo,int frames);
int fc_movie_audio_start(void);
int fc_movie_audio_pending(void);
unsigned fc_movie_audio_close(void);
#endif
