#ifndef FC_MOVIE_H
#define FC_MOVIE_H

/* The Windows movie request after both stock path probes or a successful
   open and close. A null path means neither root contained the file. */
void fc_movie_request(unsigned path,unsigned file,unsigned x,unsigned y,unsigned w,unsigned h);
int fc_movie_play(const char *file,const char *path,int x,int y,int w,int h,
                  int volume,int (*drive)(void),const char *captures);
int fc_movie_audio_open(int hz);
int fc_movie_audio_put(const float *stereo,int frames);
unsigned fc_movie_audio_close(void);
#endif
