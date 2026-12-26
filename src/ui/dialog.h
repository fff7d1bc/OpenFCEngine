/* Dialog 166 is a Win32 resource outside the DirectDraw picture. Route the
   chosen button through the existing dialog procedure, including EndDialog. */
static void dialog(uint32_t h, uint32_t id) {
    fprintf(stderr,"dialog id=%u\n",id);
    if(id!=166) {
        fprintf(stderr,"unsupported dialog %u, cancelling\n",id);
        hle_post_message(h,0x111,2,0);
        return;
    }
    audio_point("pause");
    int cmd=0x472;
#ifdef FC_DESKTOP_PLAYER
    fc_report_cancel();
    if(reader.file) {
        if(replay_window_close(1))return;
        const char *d=tape_next('D');
        if(strstr(d," action=leave"))cmd=0x471;
    } else if(!run || (window_probe && getenv("MENU_TEST"))) {
        if(fc_leave_mission()) cmd=0x471;
        /* WM_CLOSE will end the modal loop. The player chose neither
           Resume nor Leave, so do not issue or record a dialog command. */
        if(fc_window_close_requested())return;
    } else
#endif
    if(run) {
        const char *choice=getenv("PAUSE");
        if(choice && !strcmp(choice,"abort")) cmd=0x471;
    } else {
        const SDL_MessageBoxButtonData buttons[]={
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT|SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT,0x472,"Resume"},
            {0,0x471,"Leave mission"}
        };
        SDL_MessageBoxData dialog={SDL_MESSAGEBOX_INFORMATION,fc_game_window(),
            FC_PC_APP_BUILD_TITLE,"Game paused",2,buttons,NULL};
        int selected;
        if(SDL_ShowMessageBox(&dialog,&selected) && selected==0x471) cmd=selected;
    }
#ifdef FC_DESKTOP_PLAYER
    tape_dialog_tick=tape_tick;
    char cameras[sizeof " cameras="+TAPE_CAMERA_DIGITS]="";
    if(cmd!=0x471)tape_camera_suffix(cameras,1);
    tape_row('D',"tick=%u action=%s%s",tape_tick,cmd==0x471?"leave":"resume",cameras);
#endif
    audio_point(cmd==0x471?"leave":"resume");
    visit.last=0; /* The modal interval is outside play. */
    if(cmd==0x471) visit.leaving=1;
    fprintf(stderr,"pause command=%x\n",cmd);
    hle_post_message(h,0x111,(unsigned)cmd,hle_dialog_item(h,cmd));
}
