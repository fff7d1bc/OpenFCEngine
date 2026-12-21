#ifndef FC_REPLAY_MENU_H
#define FC_REPLAY_MENU_H

/* Replay transport only. The first actionable menu can appear after the
 * normal click time, especially with several Wine instances launching.
 * A poll is not a displayed frame. Acknowledge Load and Start using the
 * reader's state, and never steer an automatic mission continuation. */
enum { REPLAY_LOAD=1, REPLAY_START, REPLAY_QUIT };
typedef struct {
    int action,phase,x,y;
    unsigned at,frame,attempts;
} replay_menu;

static int replay_menu_action(unsigned ms,unsigned age,int loaded,int started,
                              int finished,int transitioning,int watch){
    if(finished)return !watch && age>650?REPLAY_QUIT:0;
    if(started || transitioning)return 0;
    if(loaded)return watch || ms>=4300?REPLAY_START:0;
    return watch || ms>=3500?REPLAY_LOAD:0;
}

static int replay_menu_step(replay_menu *s,unsigned ms,unsigned frame,int action,
                            int ready,int x,int y,int watch){
    enum { WAIT, SETTLE, MOVE, DOWN, UP };
    if(action!=s->action || !ready){
        int held=s->phase==DOWN;
        if(action!=s->action)s->attempts=0;
        s->action=action;
        s->phase=WAIT;
        /* Release a held click at its old target even if a dialog closed. */
        if(held)return 0x202;
        if(!ready)return 0;
    }
    unsigned age=ms-s->at;
    if(s->phase==WAIT){
        s->phase=SETTLE;
        s->at=ms;
        s->frame=frame;
        return 0;
    }
    if(frame==s->frame)return 0;
    if(s->phase==SETTLE || s->phase==UP){
        /* Visible playback advances one event per displayed frame.
           Preserve the comparison driver's original timing and retry gap. */
        if(s->phase==UP || !watch){
            if(age<(s->phase==UP?1250u:100u) || frame-s->frame<2)return 0;
        }
        if(s->attempts==3)return -1;
        s->attempts++;
        s->x=x;
        s->y=y;
        s->phase=MOVE;
    }else{
        if(!watch && age<120)return 0;
        s->phase++;
    }
    s->frame=frame;
    s->at=ms;
    return 0x200+s->phase-MOVE;
}
#endif
