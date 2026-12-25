/* Replays uses the same fitted frame, buttons and type as Preferences.
 * Keep six fixed slots. The controls below them do not follow a short
 * final page or a change of focus. Hit testing uses these same boxes. */
static SDL_Rect replay_pair(int right,int y){
    return (SDL_Rect){right?328:54,y,258,30};
}
static SDL_Rect replay_box(const fc_panel *p,const fc_replay_view *v,int row){
    SDL_Rect back={182,390,276,30};
    switch(v->screen){
    case FC_LIBRARY:
    case FC_BOOKMARKS:
        if(row<v->list.count)return (SDL_Rect){54,82+38*row,532,34};
        if(v->screen==FC_BOOKMARKS){
            if(row==p->rows-1)return back;
            return replay_pair(row!=v->list.count || !v->list.previous,324);
        }
        if(row>=p->rows-2)return replay_pair(row==p->rows-1,390);
        if(row==v->list.count)return (SDL_Rect){p->rows==row+3?164:54,324,312,30};
        return (SDL_Rect){382,324,204,30};
    case FC_EMPTY_LIBRARY:return replay_pair(!row,390);
    case FC_RECORDING:
        if(row<p->rows-2)return (SDL_Rect){126,185+45*row,388,36};
        /* A second click on Delete lands on Cancel, never on confirmation. */
        return replay_pair(row==p->rows-1,390);
    case FC_DAMAGED_RECORDING:
    case FC_DELETE_RECORDING:
    case FC_EDIT_NOTE:return replay_pair(row,390);
    case FC_STORAGE:
        if(row==3)return back;
        return (SDL_Rect){126,98+44*row,388,36};
    case FC_BOOKMARK:
        if(row==2)return back;
        return (SDL_Rect){126,236+45*row,388,36};
    case FC_REVIEW:
        if(row==REVIEW_RESUME)return (SDL_Rect){126,190,388,30};
        if(row==REVIEW_STOP)return back;
        if(row>=REVIEW_BACK)return (SDL_Rect){54+182*(row-REVIEW_BACK),298,168,30};
        return replay_pair(!(row&1),228+35*((row-1)/2));
    }
    return back;
}

/* Left and Right still turn pages in both lists. On an action row
 * move to the nearest enabled neighbour without executing it. */
static int replay_paged(const fc_panel *p,const fc_replay_view *v){
    if(v->screen==FC_LIBRARY)return p->rows>v->list.count+3;
    if(v->screen==FC_BOOKMARKS)return p->rows>v->list.count+1;
    return 0;
}
static int replay_across(fc_panel *p,const fc_replay_view *v,int right){
    if(replay_paged(p,v) || setting_value(p->focus))return 0;
    SDL_Rect current=replay_box(p,v,p->focus);
    int nearest=640;
    for(int row=0;row<p->rows;row++){
        if(p->inactive&(1u<<row))continue;
        SDL_Rect b=replay_box(p,v,row);
        int step=right?b.x-current.x:current.x-b.x;
        if(b.y==current.y && step>0 && step<nearest){
            p->focus=row;
            nearest=step;
        }
    }
    return 1;
}
static int replay_arrow(SDL_Rect b,double x){
    return x<b.x+30?-1:x>=b.x+b.w-30?1:0;
}
static void replay_setting(const fc_panel *p,int row,SDL_Rect b,int picker){
    int focus=p->focus==row,x=b.x*2,y=b.y*2+b.h,w=b.w*2;
    uint32_t ink=focus?CV_CREAM:CV_ICE,accent=focus?CV_GOLD:CV_WATER;
    control_button(b,"",focus,0);
    control_text(x+30,y,40,"<",3,accent);
    control_text(x+w-30,y,40,">",3,accent);
    int divide=x+60+(w-120)*2/5;
    control_text((x+60+divide)/2,y,divide-x-60,p->labels[row],3,ink);
    control_text((divide+x+w-60)/2,y,x+w-60-divide,setting_value(row),3,accent);
    if(picker)for(int i=0;i<4;i++)rect(x+w-81+2*i,y-3+2*i,14-4*i,2,accent);
}

/* In a list, align the large labels and the smaller supporting lines
 * independently. The date and saved status share the right edge. */
static void replay_text(int edge,int y,const char *s,int scale,int step,int right,uint32_t ink){
    int n=(int)strlen(s);
    text_at(edge+(right?-1:1)*((n*step-scale)/2),y,s,scale,step,n,ink);
}
static void replay_symbol(int x,int y,int mark,uint32_t ink){
    if(mark){
        rect(x-12,y-15,24,21,ink);
        for(int i=0;i<10;i++){
            rect(x-12,y+6+i,10-i,1,ink);
            rect(x+2+i,y+6+i,10-i,1,ink);
        }
    }else{
        rect(x-19,y-15,38,30,ink);
        rect(x-15,y-11,30,22,CV_INK);
        for(int i=-1;i<=1;i++)for(int side=-1;side<=1;side+=2)
            rect(x+10*i-2,y+side*13-1,4,2,CV_INK);
        for(int i=0;i<11;i++)rect(x-4+i,y-7+i*2/3,1,15-i*4/3,ink);
    }
}
static void replay_row(const fc_panel *p,const fc_replay_view *v,int row,SDL_Rect b){
    const fc_replay_caption *c=&v->list.item[row];
    int mark=v->screen==FC_BOOKMARKS,focus=p->focus==row,y=b.y*2+b.h;
    uint32_t ink=focus?CV_CREAM:CV_ICE,accent=focus?CV_GOLD:CV_WATER;
    control_button(b,"",focus,0);
    if(c->unavailable)control_text(155,y,40,"!",4,CV_GOLD);
    else replay_symbol(155,y,mark || c->saved,accent);
    rect(196,y-21,2,42,focus?CV_LIT:CV_LINE);
    replay_text(220,y-12,p->labels[row],3,19,0,ink);
    replay_text(220,y+15,c->description,2,13,0,accent);
    if(mark){
        char excerpt[39];
        snprintf(excerpt,sizeof excerpt,"%.35s%s",c->tag[0]?c->tag:"BOOKMARK",strlen(c->tag)>35?"...":"");
        replay_text(432,y,excerpt,3,18,0,c->tag[0]?ink:accent);
    }else{
        replay_text(1104,y-12,c->date,3,18,1,ink);
        replay_text(1104,y+15,c->tag,2,13,1,accent);
    }
    control_text(1138,y,34,">",3,accent);
}
/* Reserve enough space for every remaining character before choosing
 * a word break. Keep spaces so display indices stay in lockstep with
 * the editor. A long unbroken word can always occupy the full line. */
enum { NOTE_ROWS=6, NOTE_CELLS=54 };
_Static_assert(FC_REPLAY_NOTE_MAX<=NOTE_ROWS*NOTE_CELLS,"all notes must fit");
static int replay_wrap(const char *text,char lines[NOTE_ROWS][NOTE_CELLS+1]){
    int count=0,left=(int)SDL_strnlen(text,FC_REPLAY_NOTE_MAX);
    do{
        int n=SDL_min(left,NOTE_CELLS);
        if(n<left){
            int min=SDL_max(NOTE_CELLS/2,left-(NOTE_ROWS-count-1)*NOTE_CELLS);
            while(n>=min && text[n-1]!=' ')--n;
            if(n<min)n=NOTE_CELLS;
        }
        memcpy(lines[count],text,n);
        lines[count++][n]=0;
        text+=n;
        left-=n;
    }while(left);
    return count;
}
static void replay_note(const fc_replay_view *v,int center,int step){
    char lines[NOTE_ROWS][NOTE_CELLS+1];
    int count=replay_wrap(v->moment.note,lines);
    int edit=v->screen==FC_EDIT_NOTE;
    if(v->screen!=FC_REVIEW){
        int half=3*step+12;
        rect(108,center-half,1064,2*half,CV_LINE);
        rect(111,center-half+3,1058,2*half-6,CV_INK);
    }
    int caret=edit?v->moment.caret:-1;
    int y=center-step*((edit?NOTE_ROWS:count)-1)/2;
    for(int i=0;i<count;i++,y+=step){
        int length=(int)strlen(lines[i]);
        if(count==1 && !edit)control_text(640,y,1000,lines[i],3,CV_ICE);
        else replay_text(154,y,lines[i],3,18,0,CV_ICE);
        if(caret>=0 && (caret<length || i==count-1))rect(151+caret*18,y-13,2,26,CV_GOLD);
        caret-=length;
    }
}
static void replay_identity(const fc_panel *p,const fc_replay_view *v){
    int ready=v->screen==FC_RECORDING,remove=v->screen==FC_DELETE_RECORDING;
    control_text(640,ready?204:218,1064,v->info.name,4,ready?CV_WATER:CV_GOLD);
    control_text(640,ready?256:280,1064,v->info.description,3,CV_ICE);
    control_text(640,ready?310:406,1064,v->info.file,2,CV_BLUE);
    if(ready){
        const char *hint=v->status;
        if(!hint)hint=p->focus==p->rows-1?"CHECK THE FILE BEFORE DELETING IT.":
                      p->focus==1?"CHOOSE A MARK TO VIEW, PLAY OR ANNOTATE.":
                      "PAUSE WITH SPACE, ESC OR START TO ADD A BOOKMARK OR NOTE.";
        control_text(640,698,1080,hint,3,v->status?CV_GOLD:CV_WATER);
    }else{
        control_text(640,360,1064,v->info.folder,3,CV_WATER);
        if(remove){
            control_text(640,540,1064,"THIS FILE AND ALL ITS NOTES AND BOOKMARKS WILL BE LOST.",3,CV_ICE);
            control_text(640,608,1064,"THIS CANNOT BE UNDONE.",4,CV_GOLD);
        }else control_text(640,570,1064,"THIS RECORDING CANNOT PLAY.",3,CV_GOLD);
    }
}
/* Positions are half units on the 640-wide panel. The painted rail and
   the larger pointer target move together when a note is visible. */
enum { TRACK_START=140, TRACK_WIDTH=1000 };
static int replay_track_y(const fc_replay_view *v){return v->moment.note?173:252;}
static int replay_track_hit(const fc_replay_view *v,double x,double y){
    return v->screen==FC_REVIEW && v->moment.track && 2*x>=TRACK_START-12 &&
           2*x<=TRACK_START+TRACK_WIDTH+12 && fabs(2*y-replay_track_y(v)-4)<=22;
}
static void replay_preview(fc_replay_track *t,int position,int keyboard){
    if(t->position!=position || t->keyboard!=keyboard)painted=0;
    t->position=position;
    t->keyboard=keyboard;
}
static int replay_position(double x){
    return SDL_clamp((int)(2*x)-TRACK_START,0,TRACK_WIDTH);
}
static void replay_review(const fc_panel *p,const fc_replay_view *v){
    int pos=SDL_clamp(v->moment.progress,0,1000);
    int note=v->moment.note!=NULL,y=replay_track_y(v);
    const fc_replay_track *t=v->moment.track;
    int pending=t && t->position>=0;
    if(!note)control_text(640,204,1064,v->moment.clock,4,CV_ICE);
    rect(TRACK_START,y,TRACK_WIDTH,8,CV_LINE);
    rect(TRACK_START,y,pos,8,CV_WATER);
    for(unsigned i=0;i<v->moment.count;i++)
        rect(TRACK_START-2+SDL_clamp(v->moment.marks[i],0,TRACK_WIDTH),y-3,4,14,CV_ICE);
    rect(TRACK_START-4+pos,y-7,8,22,pending?CV_ICE:CV_GOLD);
    const char *hint=columns.values->hints[p->focus];
    if(pending){
        int x=TRACK_START+t->position;
        rect(x-5,y-9,10,26,CV_GOLD);
        for(int i=0;i<5;i++)rect(x-9+2*i,y-17+2*i,18-4*i,2,CV_GOLD);
        uint64_t time=t->time_at((unsigned)t->position);
        unsigned sec=(unsigned)(time/300);
        char text[48];
        snprintf(text,sizeof text,"JUMP TO %02u:%02u.%02u",sec/60,sec%60,(unsigned)(time%300/3));
        control_text(640,note?205:316,1064,text,note?2:3,CV_GOLD);
        hint=fc_pad_connected()?"START PAUSES DURING THE JUMP.":
             t->keyboard?"SHIFT + LEFT / RIGHT   FINE     ESC   PAUSE DURING JUMP":
                         "ESC PAUSES DURING THE JUMP.";
    }else if(v->status[0])control_text(640,note?205:316,1064,v->status,note?2:3,CV_GOLD);
    if(note)replay_note(v,294,27);
    control_text(640,690,1080,hint,3,CV_WATER);
    if(v->moment.warning)control_text(640,732,1080,v->moment.warning,3,CV_GOLD);
}

static void paint_replay(const fc_panel *p,const fc_replay_view *v){
    int list=v->screen==FC_LIBRARY || v->screen==FC_BOOKMARKS;
    const fc_replay_track *track=v->screen==FC_REVIEW?v->moment.track:NULL;
    panel_frame(p,v->screen==FC_REVIEW && v->moment.note?3:2,0);
    switch(v->screen){
    case FC_LIBRARY:
    case FC_BOOKMARKS:
        if(!v->list.count)control_text(640,383,1064,"CHOOSE A DIFFERENT GROUP WITH SHOW.",3,CV_WATER);
        if(v->status)control_text(640,738,1064,v->status,2,CV_GOLD);
        break;
    case FC_EMPTY_LIBRARY:
        replay_symbol(640,295,0,CV_WATER);
        if(v->status)control_text(640,390,1064,v->status,3,CV_GOLD);
        else{
            control_text(640,390,1064,"IN PREFERENCES, SET RECORD MATCHES TO ASK OR ALWAYS.",3,CV_ICE);
            control_text(640,470,1064,"OR COPY A MATCH FILE INTO OPENFCENGINE-REPLAYS.",3,CV_WATER);
        }
        break;
    case FC_RECORDING:
    case FC_DAMAGED_RECORDING:
    case FC_DELETE_RECORDING:replay_identity(p,v);break;
    case FC_STORAGE:
        control_text(640,490,1064,"AUTO CLEANUP",3,CV_WATER);
        control_text(640,544,1064,"LIMITS APPLY TO NEW UNMARKED MATCHES ON ORIGINAL MAPS.",3,CV_ICE);
        control_text(640,588,1064,"THE OLDEST ARE DELETED AS YOU RECORD MORE.",3,CV_ICE);
        control_text(640,632,1064,"BOOKMARKS, CUSTOM MAPS AND SAVED COPIES STAY.",3,CV_ICE);
        control_text(640,702,1064,"USE KEEP THIS REPLAY TO PROTECT A MATCH.",3,CV_WATER);
        break;
    case FC_BOOKMARK:
        replay_note(v,304,38);
        control_text(640,690,1064,v->status,3,CV_WATER);
        if(v->moment.warning)control_text(640,720,1064,v->moment.warning,3,CV_GOLD);
        break;
    case FC_EDIT_NOTE:
        replay_note(v,370,44);
        control_text(640,588,1064,"LEFT / RIGHT   MOVE CURSOR     BACKSPACE   ERASE",3,CV_WATER);
        if(v->moment.warning)control_text(640,676,1064,v->moment.warning,3,CV_GOLD);
        break;
    case FC_REVIEW:replay_review(p,v);break;
    }
    rect(96,756,1088,2,CV_LINE);
    for(int row=0;row<p->rows;row++){
        SDL_Rect b=replay_box(p,v,row);
        if(list && row<v->list.count){replay_row(p,v,row,b);continue;}
        if(setting_value(row)){
            replay_setting(p,row,b,v->screen==FC_REVIEW || row==v->list.count);
            continue;
        }
        int focus=p->focus==row && !(track && track->keyboard);
        int danger=(v->screen==FC_DELETE_RECORDING && row==0) ||
                   ((v->screen==FC_RECORDING || v->screen==FC_DAMAGED_RECORDING) && row==p->rows-1);
        control_button(b,danger?"":p->labels[row],focus,(p->inactive>>row)&1);
        if(danger)control_text(2*b.x+b.w,2*b.y+b.h,2*b.w-36,p->labels[row],3,focus?CV_CREAM:0xffff8172);
        if(v->screen==FC_STORAGE && row==v->selected)choice_check(b.x*2+32,b.y*2+b.h);
    }
    int pad=fc_pad_connected();
    int paged=replay_paged(p,v);
    int filter=v->screen==FC_LIBRARY && p->focus==v->list.count;
    const char *help=track && track->keyboard?
                     (pad?"LEFT / RIGHT   TIME     A   JUMP     B   CANCEL":
                          "LEFT / RIGHT   TIME     HOME / END     ENTER   JUMP     ESC   CANCEL"):
                     track && track->position>=0?"CLICK OR DRAG TO A NEW TIME":
                     v->screen==FC_EDIT_NOTE?"UP / DOWN   MOVE     ENTER   SELECT     ESC   CANCEL":
                     filter?(pad?"LEFT / RIGHT   FILTER     A   SHOW LIST     B   BACK":
                                "LEFT / RIGHT   FILTER     ENTER   SHOW LIST     ESC   BACK"):
                     paged?(pad?"LEFT / RIGHT   PAGE     A   SELECT     B   BACK":
                               "LEFT / RIGHT   PAGE     ENTER   SELECT     ESC   BACK"):
                     v->screen==FC_REVIEW?(pad?"D-PAD   MOVE     A   SELECT     B   RESUME":
                                               "ARROWS   MOVE     ENTER   SELECT     ESC   RESUME"):
                     pad?"D-PAD   MOVE      A   SELECT      B   BACK":
                         "ARROWS   MOVE      ENTER   SELECT      ESC   BACK";
    control_text(640,886,1076,help,2,CV_BLUE);
}
