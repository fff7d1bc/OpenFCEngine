/* Title-specific services in the private, single virtual desktop. */
static void get_work_area(void) {
    if(A32(0)!=0x30 || !A32(2)) hle_fatal("unexpected SystemParametersInfoA %x",A32(0));
    int32_t *r=APTR(2);
    r[0]=r[1]=0;
    r[2]=640; r[3]=480;
    RET(1,4);
}
#ifdef FC_DESKTOP_PLAYER
int fc_ui_sound(const uint8_t *samples,unsigned length);
#endif
int fc_menu_effect(unsigned id,unsigned *length);
static void play_sound(void) {
    static int stream=-1;
    if (stream>=0) {
        hle_audio_stream_close(stream);
        stream=-1;
    }
    if (!A32(0)) RET(1,3);
    if (A32(2)!=0x40005 || A32(0)<154 || A32(0)>162) {
        fprintf(stderr,"[audio] unsupported PlaySoundA id=%x flags=%x\n",A32(0),A32(2));
        RET(0,3);
    }
    unsigned length=0;
    stream=fc_menu_effect(A32(0),&length);
    fprintf(stderr,"[audio] UI resource=%u frames=%u stream=%d\n",A32(0),length,stream);
    RET(stream>=0,3);
}
static void observe_file(void);
static const win32hle_shim fc_services[]={
    {"CreateFileA", observe_file},
    {"SystemParametersInfoA", get_work_area},
    {"PlaySoundA", play_sound},
    {NULL,NULL}
};
