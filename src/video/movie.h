#ifndef FC_MOVIE_H
#define FC_MOVIE_H

/* Playback returns after the clip, a skip, an error or a close request.
   The presenter handles Help and missing briefings before repainting. */
void fc_movie_request(const char *name,unsigned x,unsigned y,unsigned w,unsigned h);
int fc_movie_play(const char *file,const char *path,int x,int y,int w,int h,
                  int volume,int (*drive)(void),const char *captures);
int fc_movie_audio_open(int hz);
/* Queue the first device period before handing the stream to the mixer. */
double fc_movie_audio_period_seconds(void);
int fc_movie_audio_put(const float *stereo,int frames);
int fc_movie_audio_start(void);
int fc_movie_audio_pending(void);
unsigned fc_movie_audio_close(void);
#endif
