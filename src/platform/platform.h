/* Title-specific services in the private, single virtual desktop. */
static void get_work_area(void) {
    if(A32(0)!=0x30 || !A32(2)) hle_fatal("unexpected SystemParametersInfoA %x",A32(0));
    int32_t *r=APTR(2);
    r[0]=r[1]=0;
    r[2]=640; r[3]=480;
    RET(1,4);
}
#ifdef FC_DESKTOP_PLAYER
#include "audio/menu_audio.h"
#include "replay/replay_session.h"
#include "ui/panel.h"
int fc_ui_sound(const uint8_t *samples,unsigned length);
#endif
int fc_menu_effect(unsigned id,unsigned *length);
/* One PlaySound channel for setup and modal panels. A new selection
   replaces the previous chime without touching any game voices. */
static int menu_sound(unsigned id,uint32_t module,unsigned flags) {
    static int stream=-1;
    if (stream>=0) {
        hle_audio_stream_close(stream);
        stream=-1;
    }
    if (!id) return 1;
    if (flags!=0x40005 || id<154 || id>162) {
        fprintf(stderr,"[audio] unsupported PlaySoundA id=%x flags=%x\n",id,flags);
        return 0;
    }
#ifdef FC_DESKTOP_PLAYER
    if (fc_effects_muted()) return 1;
#endif
    (void)module;
    unsigned length=0;
    stream=fc_menu_effect(id,&length);
    fprintf(stderr,"[audio] UI resource=%u frames=%u stream=%d\n",id,length,stream);
    return stream>=0;
}
static void play_sound(void) {
    RET(menu_sound(A32(0),A32(1),A32(2)),3);
}
#ifdef FC_DESKTOP_PLAYER
void fc_panel_click(void) {
    /* A replay viewer suspends its entire mixer. Never queue a delayed
       click to be heard when the recorded game resumes. */
    if (!fc_watching()) menu_sound(154,0,0x40005);
}
#endif
static void observe_file(void);
static const win32hle_shim fc_services[]={
    {"CreateFileA", observe_file},
    {"SystemParametersInfoA", get_work_area},
    {"PlaySoundA", play_sound},
    {NULL,NULL}
};
