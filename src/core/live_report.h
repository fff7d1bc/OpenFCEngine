#ifndef FC_LIVE_REPORT_H
#define FC_LIVE_REPORT_H
#include <SDL3/SDL.h>

/* A report is an explicit player action. Samples are from the game's
   submission hook, before window scaling. They cannot establish scanout. */
typedef struct {
    unsigned tick,update,clock,delta,gap_us,update_draw_us,draw_submit_us;
    unsigned media_id,media_origin,media_flags;
} fc_report_sample;

typedef struct {
    int hd,wide,msaa,window_w,window_h,output_w,output_h;
    char device[192];
} fc_report_display;

const char *fc_session_logs(void);
#ifdef _WIN32
typedef wchar_t fc_report_char;
#else
typedef char fc_report_char;
#endif
int fc_report_digest(const fc_report_char *file,char hex[65]);
SDL_Surface *fc_report_pixels(fc_report_display *display,const uint8_t *px,int pitch);
void fc_report_visit(unsigned id,const char *archive,const char *sha);
void fc_report_finish(void);
void fc_report_cancel(void);
int fc_report_key(int down,int playing);
const char *fc_report_status(int stick_shortcut,int report_f9);
void fc_report_submit(fc_report_sample sample,const uint8_t *px,int pitch,
                      const char *probe_dir,const char *engine,const char *recording);
#endif
