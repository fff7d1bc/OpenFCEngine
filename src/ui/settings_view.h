/* Preferences uses the same fitted 640 x 480 panel and input loop as Controls.
 * The screen column leaves room for a drawing of the pending game view.
 * Sizes here are logical pixels. The drawing primitives use half pixels. */
static SDL_Rect preferences_box(int row){
    if(row<4)return (SDL_Rect){66,82+52*row,508,44};
    if(row==4)return (SDL_Rect){182,300,276,28};
    return (SDL_Rect){row==5?98:328,391,214,28};
}

/* Pixel icons for the four sections, in the same palette as Controls. */
static void preferences_symbol(int row,int x,int y,uint32_t ink){
    switch(row){
    case 0:
        rect(x-25,y-19,50,33,ink);
        rect(x-21,y-15,42,25,CV_INK);
        rect(x-4,y+14,8,4,ink);
        rect(x-15,y+18,30,4,ink);
        break;
    case 1:
        rounded(x,y-3,54,30,9,ink);
        for(int i=0;i<2;i++)rounded(x+(i?20:-20),y+9,14,18,5,ink);
        rect(x-20,y-5,16,5,CV_INK);
        rect(x-15,y-11,5,17,CV_INK);
        disk(x+10,y-1,4,CV_INK);
        disk(x+18,y-8,4,CV_INK);
        break;
    case 2:
        rect(x-23,y-8,14,16,ink);
        for(int i=0;i<6;i++)rect(x-9+i*2,y-9-i*2,2,18+i*4,ink);
        for(int i=0;i<2;i++){
            int w=i*8+9,h=i*6+5;
            rect(x+w,y-h,4,h*2,ink);
            rect(x+w-3,y-h-4,4,5,ink);
            rect(x+w-3,y+h-1,4,5,ink);
        }
        break;
    case 3:
        disk(x,y,21,ink);
        disk(x,y,17,CV_INK);
        disk(x,y,10,ink);
        break;
    }
}
static void paint_preferences(const fc_panel *p,const fc_panel_values *values){
    panel_frame(p,2,0);
    for(int row=0;row<p->rows;row++){
        int disabled=(p->inactive>>row)&1,focus=p->focus==row;
        SDL_Rect b=preferences_box(row);
        control_button(b,row<4?"":p->labels[row],focus,disabled);
        if(row>=4)continue;
        int x=2*b.x,y=2*b.y+b.h;
        uint32_t ink=disabled?0xff65789e:focus?CV_CREAM:CV_ICE;
        uint32_t accent=disabled?0xff65789e:focus?CV_GOLD:CV_WATER;
        preferences_symbol(row,x+62,y,accent);
        rect(x+124,y-27,2,54,disabled?0xff263759:focus?CV_LIT:CV_LINE);
        const char *name=p->labels[row],*detail=values->row[row];
        text_at(x+154+((int)strlen(name)*20-3)/2,y-15,name,3,20,20,ink);
        text_at(x+154+((int)strlen(detail)*14-2)/2,y+16,detail,2,14,55,accent);
        if(!disabled)text_at(x+b.w*2-40,y,">",4,24,1,accent);
    }
    rect(96,692,1088,2,CV_LINE);
    const char *status=values->status;
    int warn=status[0]==FC_PANEL_HEADING[0];
    control_text(640,736,1076,status+warn,3,warn?CV_GOLD:CV_ICE);
    control_text(640,886,1076,fc_pad_connected()?
        "D-PAD   MOVE      A   SELECT      B   BACK":"ARROWS   MOVE      ENTER   SELECT      ESC   BACK",2,CV_BLUE);
}

/* Keys step by one detent. A mouse can go straight to any detent between
 * the two end stops, or use the minus and plus buttons for fine edits. */
enum { AUDIO_START=192, AUDIO_END=452, AUDIO_STEPS=20,
       AUDIO_MINUS=AUDIO_START-17, AUDIO_PLUS=AUDIO_END+17 };
static int audio_button(double x){
    if(fabs(x-AUDIO_MINUS)<12)return -1;
    if(fabs(x-AUDIO_PLUS)<12)return 1;
    return 0;
}
static SDL_Rect audio_box(int row){
    if(row==4)return (SDL_Rect){182,391,276,28};
    if(row==3)return (SDL_Rect){118,303,404,28};
    return (SDL_Rect){70,89+68*row,500,57};
}
static int audio_position(double x){
    return SDL_clamp((int)lround((x-AUDIO_START)*AUDIO_STEPS/(AUDIO_END-AUDIO_START)),0,AUDIO_STEPS);
}
static void paint_audio(const fc_panel *p,const fc_audio_view *audio){
    panel_frame(p,2,0);
    for(int i=0;i<3;i++){
        SDL_Rect b=audio_box(i);
        int focus=p->focus==i,y=b.y*2+b.h;
        int step=i==audio->dragging?audio->position:audio->step[i];
        uint32_t ink=focus?CV_CREAM:CV_ICE,accent=focus?CV_GOLD:CV_WATER;
        control_button(b,"",focus,0);
        control_text(238,y,170,p->labels[i],3,ink);
        control_text(AUDIO_MINUS*2,y,36,"-",4,accent);
        control_text(AUDIO_PLUS*2,y,36,"+",4,accent);
        for(int j=0;j<AUDIO_STEPS;j++){
            int delta=2*(AUDIO_END-AUDIO_START)/AUDIO_STEPS;
            int h=j%5==4?38:30;
            rect(AUDIO_START*2+j*delta+2,y-h/2,delta-4,h,
                j<step?accent:focus?CV_LIT:CV_LINE);
        }
        char draft[16];
        snprintf(draft,sizeof draft,"%d%%",step*(i==2?10:5));
        control_text(1042,y,140,i==audio->dragging?draft:setting_value(i),3,ink);
    }
    char limiter[40];
    snprintf(limiter,sizeof limiter,"%s     %s",p->labels[3],setting_value(3));
    control_button(audio_box(3),limiter,p->focus==3,0);
    control_text(640,706,1064,"PEAK LIMITER REDUCES DISTORTION IN LOUD FIGHTS.",2,CV_WATER);
    control_button(audio_box(4),p->labels[4],p->focus==4,0);
    control_text(640,886,1078,fc_pad_connected()?
        "UP / DOWN   SELECT     LEFT / RIGHT   ADJUST     B   BACK":
        "CLICK A BAR OR USE LEFT / RIGHT TO ADJUST     ESC   BACK",2,CV_BLUE);
}

static SDL_Rect display_box(const fc_panel *p,const fc_display_view *v,int row){
    if(!v->descriptions && row>=p->rows-2)
        return (SDL_Rect){row==p->rows-1?326:44,403,270,28};
    if(row==p->rows-1)return (SDL_Rect){182,403,276,28};
    /* Picture Options keeps the chart under two visibility controls.
       The five effects on the right each have a one-line caption. */
    int spacing=v->descriptions?53:37;
    if(row<v->first_hd)return (SDL_Rect){44,110+spacing*row,242,28};
    return (SDL_Rect){296,110+spacing*(row-v->first_hd),300,28};
}
static SDL_Rect settings_box(const fc_panel *p,const fc_panel_values *v,int row){
    if(v->page==FC_SETTINGS_HOME)return preferences_box(row);
    if(v->page==FC_SETTINGS_AUDIO)return audio_box(row);
    return display_box(p,v->display,row);
}

/* Up and Down visit a whole column before wrapping into the next one.
 * Across the gap, land on the nearest enabled row in the other column.
 * With 480p selected the entire right column can be unavailable. */
static void display_across(fc_panel *p,const fc_display_view *v,int right){
    int end_hd=p->rows-(v->descriptions?1:2);
    if(!v->descriptions && p->focus>=end_hd){
        p->focus=end_hd+right;
        return;
    }
    int from=display_box(p,v,p->focus).y,best=INT_MAX;
    int first=right?v->first_hd:0,end=right?end_hd:v->first_hd;
    for(int row=first;row<end;row++){
        if(p->inactive&(1u<<row))continue;
        int d=abs(display_box(p,v,row).y-from);
        if(d<best){best=d;p->focus=row;}
    }
}

/* A fixed anchor at either end keeps the labels still as the value changes.
 * The small drop-down marker distinguishes lists from one-press toggles. */
static void picture_button(SDL_Rect b,const char *name,const char *value,int focus,int disabled,int picker){
    control_button(b,value?"":name,focus,disabled);
    if(!value)return;
    int y=2*b.y+b.h,step=18;
    int left=2*(b.x+10),right=2*(b.x+b.w-20);
    uint32_t ink=disabled?0xff65789e:focus?CV_CREAM:CV_ICE;
    uint32_t accent=disabled?0xff65789e:focus?CV_GOLD:CV_WATER;
    text_at(left+((int)strlen(name)*step-3)/2,y,name,3,step,17,ink);
    text_at(right-((int)strlen(value)*step-3)/2,y,value,3,step,13,accent);
    if(picker){
        int x=2*(b.x+b.w-11);
        for(int i=0;i<4;i++)rect(x-7+i*2,y-3+i*2,14-4*i,2,accent);
    }
}

static void display_button(const fc_panel *p,const fc_display_view *v,int row){
    picture_button(display_box(p,v,row),p->labels[row],setting_value(row),p->focus==row,
                   (p->inactive>>row)&1,v->pickers&(1u<<row));
}

static void display_diagram(const fc_display_view *v){
    /* Fit each ratio by height. The outline is the game frame, not the
     * monitor. The renderer can fit this frame into a different output. */
    int w=100*v->width/v->height;
    const int cx=195,cy=646;
    int left=cx-w/2;
    rect(left-3,cy-53,w+6,106,CV_BLUE);
    rect(left,cy-50,w,100,CV_INK);
    for(int i=1;i<4;i++){
        rect(left+w*i/4,cy-48,2,96,0xff123068);
        rect(left+2,cy-50+i*25,w-4,2,0xff123068);
    }
    rect(cx-48,cy-17,96,34,CV_INK);
    control_text(cx,cy,96,v->aspect,3,CV_WATER);
    char dimensions[32];
    snprintf(dimensions,sizeof dimensions,"%dX%d",v->width,v->height);
    control_text(437,620,256,v->locked?"CURRENT GAME VIEW":"GAME VIEW ON SAVE",2,CV_BLUE);
    control_text(437,666,256,dimensions,4,CV_GOLD);
}

static void brightness_chart(const fc_display_view *v){
    /* Use the actual curve with neutral black and white end points.
       Keep the comparison static even when editing the flash setting. */
    for(int row=0;row<2;row++){
        int y=478+row*150;
        control_text(330,y,478,row?"YOUR BRIGHTNESS":"DEFAULT BRIGHTNESS",2,CV_BLUE);
        for(int i=0;i<16;i++){
            int gray=fc_midtone_channel(17*i,255,row?v->brightness:0);
            rect(106+28*i,y+24,28,40,0xff000000u+0x10101u*gray);
        }
    }
}
static void paint_display(const fc_panel *p,const fc_display_view *v){
    panel_frame(p,2,0);
    control_text(330,183,480,v->descriptions?"VISIBILITY":"SCREEN",3,CV_WATER);
    control_text(892,183,598,v->descriptions?"HD EFFECTS":"HD APPEARANCE",3,CV_WATER);
    for(int row=0;row<p->rows;row++){
        display_button(p,v,row);
        if(v->descriptions && v->descriptions[row]){
            SDL_Rect b=display_box(p,v,row);
            control_text(2*b.x+b.w,2*(b.y+b.h)+16,2*b.w,v->descriptions[row],2,
                         (p->inactive>>row)&1?0xff65789e:CV_ICE);
        }
    }
    if(v->descriptions)brightness_chart(v);
    else display_diagram(v);
    rect(96,758,1088,2,CV_LINE);
    control_text(640,781,1088,columns.values->hints[p->focus],3,CV_WATER);
    control_text(640,890,1088,v->status,2,CV_GOLD);
}
