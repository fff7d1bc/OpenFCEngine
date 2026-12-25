/* Original gamepad guide, laid out on the panel's half-unit grid.
 * The controller shape, button caps and indicators use no image assets.
 * Input geometry below stays in the same 640 by 480 units as other menus. */
#include "key_guide.h"
static const fc_control_view *control_page;
static SDL_Rect control_box(fc_controls_page page,int row){
    if(page==FC_CONTROLS_REMAP){
        if(row==FC_REMAP_BACK)return (SDL_Rect){181,402,278,26};
        if(row>=FC_UNMAP)return (SDL_Rect){464,82+32*(row-FC_UNMAP),116,26};
        return (SDL_Rect){60,82+32*row,394,26};
    }
    if(page==FC_CONTROLS_HOME)
        return (SDL_Rect){(row&1)?330:54,288+34*(row/2),256,28};
    if(page==FC_CONTROLS_STICKS && row<2)return (SDL_Rect){127,291+36*row,386,28};
    int cy=page==FC_CONTROLS_PRESET?310+36*row:
           page==FC_CONTROLS_PAUSE?349+36*row:407;
    return (SDL_Rect){182,cy-14,276,28};
}
/* Navigate by action, keeping the column when the next row has an
 * available Unmap button. The last row spans both columns. */
static int remap_direction(fc_panel *p,SDL_Scancode key){
    int right=p->focus>=FC_UNMAP;
    int row=right?p->focus-FC_UNMAP:p->focus;
    if(key==SDL_SCANCODE_LEFT || key==SDL_SCANCODE_RIGHT)right=key==SDL_SCANCODE_RIGHT;
    else if(key==SDL_SCANCODE_UP || key==SDL_SCANCODE_DOWN)
        row=(row+(key==SDL_SCANCODE_UP?FC_REMAP_BACK:1))%(FC_REMAP_BACK+1);
    else return 0;
    p->focus=right && row!=FC_REMAP_BACK && !(p->inactive&(1u<<(row+FC_UNMAP)))?row+FC_UNMAP:row;
    return 1;
}
static int control_direction(fc_controls_page page,int *focus,SDL_Scancode key){
    int f=*focus;
    if(key==SDL_SCANCODE_LEFT || key==SDL_SCANCODE_RIGHT){
        if(page==FC_CONTROLS_STICKS)return f==2;
        if(page==FC_CONTROLS_HOME)
            *focus=f-f%2+(key==SDL_SCANCODE_RIGHT);
        else if(page==FC_CONTROLS_PRESET)
            *focus=(f+(key==SDL_SCANCODE_RIGHT?1:2))%3;
        return 1;
    }
    if(page!=FC_CONTROLS_HOME)return 0;
    /* Finish the current column before wrapping into the other one.
       Keep Left and Right spatial, so both routes reach every control. */
    if(key==SDL_SCANCODE_UP)*focus=f<2?7-f:f-2;
    else if(key==SDL_SCANCODE_DOWN)*focus=f>=6?7-f:f+2;
    else return 0;
    return 1;
}
enum {
    CV_ICE=0xffddecff, CV_WATER=0xff8adfff, CV_BLUE=0xff76baff,
    CV_LINE=0xff245eae, CV_INK=0xff02091e, CV_GOLD=0xffffbf37,
    CV_CREAM=0xffffefb8, CV_LIT=0xff663203
};
static void control_text(int cx,int cy,int width,const char *s,int scale,uint32_t color){
    int n=(int)strlen(s);
    if(!n)return;
    while(scale>2 && n*6*scale>width)scale--;
    int step=SDL_min(width/n,scale*6+1);
    if(step<6*scale)step=6*scale;
    text_at(cx,cy,s,scale,step,width/step,color);
}
static void control_button(SDL_Rect b,const char *name,int selected,int disabled){
    int x=b.x*2,y=b.y*2,w=b.w*2,h=b.h*2;
    for(int i=0;i<h;i++){
        int edge=SDL_min(i,h-i-1);
        int d=SDL_max(0,12-edge);
        uint32_t line=disabled?0xff263759:selected?CV_GOLD:0xff2788ee;
        uint32_t fill=disabled?0xff08112a:selected?0xff271200:0xff010822;
        uint32_t glow=disabled?0:selected?0x050300:0x000106;
        rect(x+d,y+i,w-d*2,1,line);
        int t=27-i*56/h;
        if(edge>=2)rect(x+d+2,y+i,w-d*2-4,1,fill+glow*(t*t/32));
    }
    control_text(x+w/2,y+h/2,w-36,name,3,disabled?0xff65789e:selected?CV_CREAM:CV_ICE);
}
static void rounded(int cx,int cy,int w,int h,int radius,uint32_t color){
    for(int j=0;j<h;j++){
        int d=SDL_max(0,radius-SDL_min(j,h-j-1)-1);
        int cut=radius-(int)sqrt((double)(radius*radius-d*d));
        rect(cx-w/2+cut,cy-h/2+j,w-2*cut,1,color);
    }
}
static void disk(int x,int y,int r,uint32_t ink){
    rounded(x,y,2*r,2*r,r,ink);
}
/* Each section describes one half of the case. The gap below the
 * bridge widens towards the ends of the two handles. */
static void controller_shell(void){
    static const int shape[][3]={
        {214,135,0},{216,153,0},{221,171,0},{228,184,0},{237,194,0},
        {251,203,0},{277,215,0},{333,231,0},{394,243,0},{447,246,0},
        {458,245,0},{459,245,84},{463,244,108},{471,242,123},
        {485,237,137},{493,229,146},{499,216,157},{502,201,170}
    };
    for(unsigned i=1;i<SDL_arraysize(shape);i++){
        const int *a=shape[i-1],*b=shape[i];
        for(int y=a[0];y<b[0];y++){
            int outer=a[1]+(b[1]-a[1])*(y-a[0])/(b[0]-a[0]);
            int inner=a[2]+(b[2]-a[2])*(y-a[0])/(b[0]-a[0]);
            int light=SDL_max(0,(490-y)/13);
            uint32_t fill=0xff0a1934+light*0x010204;
            int width=outer-inner;
            for(int side=-1;side<=1;side+=2){
                int x=640+(side<0?-outer:inner);
                rect(x,y,width,1,0xff669cd6);
                if(y<217 || y>=499)continue;
                int edge=inner?4:0;
                rect(x+(side<0?4:edge),y,width-4-edge,1,0xff11284d);
                edge=inner?9:0;
                if(y>=223 && y<493 && width>21)
                    rect(x+(side<0?11:edge),y,width-11-edge,1,fill);
            }
        }
    }
    /* Grip marks. */
    for(int i=0;i<5;i++)for(int s=-1;s<=1;s+=2){
        rounded(640+s*(203-i*3),408+i*13,44,6,3,0xff061128);
        rounded(640+s*(203-i*3),408+i*13+2,38,2,1,0xff27467a);
    }
    rect(557,455,166,2,0xff11284d);
    rect(551,457,178,3,0xff669cd6);
}
static void thumb(int x,int y,int dx,int dy,int lit,const char *letter){
    disk(x,y,51,0xff365988);
    disk(x,y,48,CV_INK);
    int sx=x+dx*11/100,sy=y+dy*11/100;
    disk(sx,sy,36,lit?CV_GOLD:0xff6598c9);
    disk(sx,sy+1,33,lit?CV_LIT:0xff132648);
    disk(sx,sy,26,lit?0xff92480b:0xff243f69);
    disk(sx,sy,23,lit?CV_LIT:0xff0b1c39);
    control_text(sx,sy,32,letter,3,lit?CV_CREAM:CV_ICE);
}
static void cross(int x,int y,int w,int l,uint32_t ink){
    rounded(x,y,w,l,6,ink);
    rounded(x,y,l,w,6,ink);
}
static void dpad(int x,int y,Uint32 bits){
    disk(x,y,52,0xff0a1834);
    cross(x,y,37,97,0xff517faf);
    cross(x,y,31,91,CV_INK);
    cross(x,y,24,85,0xff223f6c);
    static const int arrow[][3]={
        {0,-1,SDL_GAMEPAD_BUTTON_DPAD_UP},{0,1,SDL_GAMEPAD_BUTTON_DPAD_DOWN},
        {-1,0,SDL_GAMEPAD_BUTTON_DPAD_LEFT},{1,0,SDL_GAMEPAD_BUTTON_DPAD_RIGHT}
    };
    for(int i=0;i<4;i++){
        int dx=arrow[i][0],dy=arrow[i][1],on=bits&(1u<<arrow[i][2]);
        if(on)rounded(x+dx*30,y+dy*30,26,26,3,CV_GOLD);
        for(int j=0;j<8;j++){
            int t=34-j;
            rect(x+dx*t-abs(dy)*j,y+dy*t-abs(dx)*j,1+2*abs(dy)*j,1+2*abs(dx)*j,
                 on?CV_INK:CV_BLUE);
        }
    }
}
static void pad_key(int x,int y,const char *name,int lit,uint32_t color,int w,int h){
    int r=SDL_min(w,h)/3;
    rounded(x,y,w,h,r,lit?CV_GOLD:color);
    rounded(x,y,w-4,h-4,r-2,lit?CV_LIT:CV_INK);
    control_text(x,y,w-10,name,h>42?3:2,lit?CV_CREAM:color);
}
static void pad_callout(int side,int i,const char *cap,const char *action,int on,uint32_t color){
    static const int y[]={180,232,296,350,410,464,525};
    int left=side<0;
    int x=left?125:1155;
    int wide=strlen(cap)>2?84:60;
    pad_key(x,y[i],cap,on,color,wide,38);
    /* Give each column a single edge. Hold the glyph size across the
     * whole diagram and tighten spacing on longer action names. */
    int n=(int)strlen(action);
    if(!n)return;
    int step=SDL_min(18,208/n);
    int cx=left?183+(n*step-3)/2:1097-(n*step-3)/2;
    text_at(cx,y[i],action,3,step,13,on?CV_GOLD:CV_ICE);
}
static int stick_in_use(unsigned role,int axes){
    return role!=FC_STICK_OFF && ((axes&FC_PAD_MOVED_X) || (fc_stick_moves(role) && (axes&FC_PAD_MOVED_Y)));
}
static void draw_gamepad(const fc_control_view *v,int preset){
    static const fc_pad_layout layouts[]={FC_PAD_LAYOUT_DEFAULT,FC_PAD_LAYOUT_CLASSIC};
    const fc_pad_layout *layout=v->layout;
    if(v->page==FC_CONTROLS_PRESET && (unsigned)preset<2)layout=&layouts[preset];
    fc_pad_info idle={0};
    const fc_pad_info *p=v->page==FC_CONTROLS_TEST?v->info:&idle;
    const int *a=p->percent;
    unsigned held=p->held,buttons=p->buttons;
    static const char *const legacy[]={
        [FC_PAD_A]="A",[FC_PAD_B]="SPACE",[FC_PAD_X]="Z",[FC_PAD_Y]="TAB",
        [FC_PAD_LB]="Q",[FC_PAD_RB]="W",[FC_PAD_LT]="UNUSED",[FC_PAD_RT]="Z",
        [FC_PAD_BACK]="E",[FC_PAD_OLD_TILT]="UNUSED"
    };
    const char *names[SDL_arraysize(legacy)];
    for(unsigned i=0;i<SDL_arraysize(legacy);i++)
        names[i]=v->direct?fc_pad_action_name(layout->binding[i]):legacy[i];
    static const uint32_t face[]={0xff63ec98,0xffff8172,0xff69b7ff,0xffffd463};
    static const char *const letters[]={"A","B","X","Y"};
    static const int position[][2]={{786,350},{830,306},{742,306},{786,262}};
    static const int rows[]={5,4,3,2};
    for(int s=0;s<2;s++){
        int sign=2*s-1,x=640+sign*142;
        unsigned t=s?FC_PAD_RT:FC_PAD_LT,b=s?FC_PAD_RB:FC_PAD_LB;
        int trigger=!!(held&(1u<<t)),bumper=!!(held&(1u<<b));
        pad_callout(sign,0,s?"RT":"LT",names[t],trigger,CV_BLUE);
        pad_callout(sign,1,s?"RB":"LB",names[b],bumper,CV_BLUE);
        pad_key(x,174,s?"RT":"LT",trigger,CV_BLUE,84,42);
        pad_key(x,216,s?"RB":"LB",bumper,CV_WATER,124,36);
    }
    int pushed=buttons&(1u<<SDL_GAMEPAD_BUTTON_LEFT_STICK);
    int moved=p->stick_active;
    thumb(492,307,a[0],a[1],pushed||moved,"L");
    thumb(707,401,a[2],a[3],p->right_stick_active || (buttons&(1u<<SDL_GAMEPAD_BUTTON_RIGHT_STICK)),"R");
    dpad(565,400,buttons);
    pad_key(585,299,"BACK",held&(1u<<FC_PAD_BACK),CV_BLUE,68,31);
    pad_key(672,299,"START",p->start_held,CV_BLUE,78,31);
    for(int k=0;k<3;k++)rect(625+k*12,351,7,9+4*k,0xff3f97ed);
    for(int i=FC_PAD_A;i<=FC_PAD_Y;i++){
        int on=held&(1u<<i),x=position[i][0],y=position[i][1];
        disk(x,y,24,0xff06112b);
        disk(x,y,21,on?CV_GOLD:face[i]);
        disk(x,y,18,on?CV_LIT:CV_INK);
        control_text(x,y,30,letters[i],3,on?CV_CREAM:face[i]);
        pad_callout(1,rows[i],letters[i],names[i],on,face[i]);
    }
    unsigned directions=(1u<<SDL_GAMEPAD_BUTTON_DPAD_UP)|(1u<<SDL_GAMEPAD_BUTTON_DPAD_DOWN)|
                        (1u<<SDL_GAMEPAD_BUTTON_DPAD_LEFT)|(1u<<SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    pad_callout(-1,2,"L",v->direct?fc_stick_name(v->layout->left_stick):"ARROW KEYS",
                v->direct?stick_in_use(v->layout->left_stick,moved):moved,CV_WATER);
    pad_callout(-1,3,"D-PAD",v->direct?"MOVE / TURN":"ARROW KEYS",buttons&directions,CV_WATER);
    pad_callout(-1,4,"BACK",names[FC_PAD_BACK],held&(1u<<FC_PAD_BACK),CV_BLUE);
    pad_callout(-1,5,"START","PAUSE",p->start_held,CV_BLUE);
    /* A click is independent of the direction shown by the stick.
       Keep the familiar preset artwork when both clicks are free. */
    if(v->direct)for(int i=FC_PAD_L3;i<=FC_PAD_R3;i++){
        unsigned action=layout->binding[i];
        if(action!=FC_PAD_UNUSED)
            pad_callout(i==FC_PAD_L3?-1:1,6,i==FC_PAD_L3?"L3":"R3",
                        fc_pad_action_name(action),held&(1u<<i),CV_BLUE);
    }
    char tilt[54];
    int old_tilt=v->direct && layout->binding[FC_PAD_OLD_TILT]!=FC_PAD_UNUSED;
    if(old_tilt)snprintf(tilt,sizeof tilt,"R STICK LEFT / RIGHT    %s",names[FC_PAD_OLD_TILT]);
    else snprintf(tilt,sizeof tilt,"R STICK    %s",v->direct?fc_stick_name(v->layout->right_stick):"OFF");
    int active=old_tilt?!!(held&(1u<<FC_PAD_OLD_TILT)):v->direct && stick_in_use(v->layout->right_stick,p->right_stick_active);
    control_text(640,525,472,tilt,2,active?CV_GOLD:CV_WATER);
}
static const char *stick_help(const fc_pad_layout *layout,int focus){
    if(focus==2)return "THE D-PAD ALWAYS MOVES AND TURNS.";
    if(focus==1 && layout->binding[FC_PAD_OLD_TILT]!=FC_PAD_UNUSED)
        return "OLDER BINDING   BOTH DIRECTIONS TRIGGER THE SAME BUTTON.";
    switch(focus==0?layout->left_stick:layout->right_stick){
    case FC_STICK_CLASSIC:return "CLASSIC   UP / DOWN TO MOVE. LEFT / RIGHT TO TURN.";
    case FC_STICK_MOVE_STRAFE:return "UP / DOWN TO MOVE. LEFT / RIGHT TO STRAFE.";
    case FC_STICK_TURN:return "LEFT / RIGHT TO TURN. UP / DOWN IGNORED.";
    case FC_STICK_STRAFE:return "LEFT / RIGHT TO STRAFE. UP / DOWN IGNORED.";
    default:return "NO MOVEMENT IN PLAY. STICK CLICKS STILL WORK.";
    }
}
static void split_key_table(const fc_key_guide *guide,const char *shortcut){
    control_text(277,171,316,"PLAYER ONE",3,CV_WATER);
    control_text(640,171,316,"ACTION",3,CV_BLUE);
    control_text(1003,171,316,"PLAYER TWO",3,CV_WATER);
    rect(96,428,1088,2,CV_LINE);
    for(int row=0;row<FC_KEY_ROWS;row++){
        int y=204+34*row+(row>=7?8:0),index;
        const char *action;
        fc_key_guide_row(row,&index,&action);
        control_text(640,y,310,action,3,CV_ICE);
        for(int p=0;p<2;p++){
            int x=p?1003:277;
            int shared=guide->shared[p]&(1u<<index);
            rounded(x,y,300,30,9,shared?CV_GOLD:CV_LINE);
            rounded(x,y,296,26,7,shared?CV_LIT:CV_INK);
            control_text(x,y,282,guide->name[p][index],3,shared?CV_CREAM:CV_WATER);
        }
    }
    control_text(640,699,1060,guide->shared[0]?"GOLD KEYS CONTROL BOTH PLAYERS":"NO SHARED KEYS",
                 3,guide->shared[0]?CV_GOLD:CV_BLUE);
    control_text(640,747,1060,shortcut,2,CV_BLUE);
}
static void key_table(const fc_key_guide *guide,int report_f9){
    const char *shortcut=report_f9?"ESC   PAUSE             F9   SAVE A FRAME REPORT":
                                   "ESC   PAUSE             F8   SAVE A FRAME REPORT";
    if(guide->players==2){
        split_key_table(guide,shortcut);
        return;
    }
    for(int col=0;col<2;col++){
        int x=col?658:98;
        control_text(x+130,173,252,col?"ACTIONS":"MOVEMENT",3,CV_WATER);
        for(int i=0;i<7;i++){
            int y=229+57*i,k=i+7*col,index;
            const char *action;
            fc_key_guide_row(k,&index,&action);
            rect(x,y-29,523,2,0xff123668);
            control_text(x+130,y,258,action,3,CV_ICE);
            pad_key(x+397,y,guide->name[0][index],0,CV_WATER,235,44);
        }
    }
    control_text(640,674,1050,shortcut,3,CV_GOLD);
    control_text(640,734,1060,"MENUS     ARROWS OR TAB TO MOVE     ENTER TO SELECT     ESC TO GO BACK",2,CV_BLUE);
}
static void control_test(const fc_control_view *v){
    const fc_pad_info *p=v->info;
    char line[96];
    const int *a=p->percent;
    control_text(640,592,1100,p->input,3,CV_GOLD);
    snprintf(line,sizeof line,"LEFT STICK   %4d%%  %4d%%      RIGHT STICK   %4d%%  %4d%%",a[0],a[1],a[2],a[3]);
    control_text(640,645,1100,line,3,CV_ICE);
    snprintf(line,sizeof line,"LT   %3d%%        RT   %3d%%        DEAD ZONE   %d%%",
             a[4],a[5],v->direct?v->layout->deadzone:25);
    control_text(640,691,1100,line,3,CV_ICE);
    control_text(640,750,1060,!p->connected?"CONNECT A GAMEPAD OR USE A STEAM GAMEPAD LAYOUT.":
                 v->follow_auto && p->count>1?"AUTO   PRESS A D-PAD DIRECTION ON THE PAD YOU WANT TO TEST.":
                 "PRESS A BUTTON TO LIGHT UP ITS ACTION.",2,CV_BLUE);
}
static void control_border(void){
    /* All artwork stays inside this frame, including at the narrowest
     * fitted (4:3) menu size. */
    for(int y=30;y<930;y++){
        int d=SDL_min(y-30,929-y),cut=SDL_max(0,27-d);
        uint32_t color=d<3?0xff4b9aff:d<7?0xff103780:
                       ((y&3)==0?0xff0a1940:0xff071333);
        rect(60+cut,y,1160-2*cut,1,color);
    }
    for(int i=0;i<5;i++)rect(96+13*i,62,8,20,0xff207de9+i*0x010b01);
    rect(171,71,186,2,0xff207de9);
    rect(923,71,256,2,0xff207de9);
    rect(96,143,1088,2,CV_LINE);
}
static void panel_frame(const fc_panel *p,int subtitle_scale,int gamepad){
    border(gamepad?BORDER_PAD:BORDER_GUIDE);
    control_text(640,72,546,p->title,4,CV_WATER);
    control_text(640,116,1082,p->body,subtitle_scale,CV_ICE);
}
static void paint_controls(fc_panel *p,const fc_control_view *v){
    panel_frame(p,2,v->page!=FC_CONTROLS_KEYBOARD && v->page!=FC_CONTROLS_REMAP);
    if(v->page==FC_CONTROLS_KEYBOARD)key_table(v->keyboard,v->report_f9);
    else if(v->page!=FC_CONTROLS_REMAP){
        draw_gamepad(v,p->focus);
        rect(96,552,1088,2,CV_LINE);
    }
    switch(v->page){
    case FC_CONTROLS_PRESET:
        if(v->layout->binding[FC_PAD_OLD_TILT]!=FC_PAD_UNUSED)
            control_text(640,829,1080,"BOTH PRESETS REMOVE YOUR OLD RIGHT STICK TILT BINDING.",2,CV_GOLD);
        else
            control_text(640,829,1080,"BUTTON PRESETS KEEP YOUR STICK MOVEMENT AND DEAD ZONE.",2,CV_ICE);
        break;
    case FC_CONTROLS_STICKS:
        control_text(640,750,1080,stick_help(v->layout,p->focus),3,CV_WATER);
        break;
    case FC_CONTROLS_TEST:control_test(v);break;
    case FC_CONTROLS_PAUSE: {
        char report[64];
        snprintf(report,sizeof report,"%s%s   SAVE A FRAME REPORT",
                v->report_f9?"F9":"F8",v->report_shortcut?" OR BOTH STICKS":"");
        control_text(640,592,1080,report,2,CV_BLUE);
        control_text(640,628,1100,"CHANGE BUTTONS AND STICKS IN PREFERENCES FROM THE MAIN MENU.",2,CV_ICE);
        break;
    }
    default:break;
    }
    for(int i=0;i<p->rows;i++){
        SDL_Rect box=control_box(v->page,i);
        int stick=v->page==FC_CONTROLS_STICKS && i<2;
        control_button(box,stick?"":p->labels[i],i==p->focus,p->inactive&(1u<<i));
        if(stick){
            /* Keep arrows on their clickable side for every label width. */
            int y=2*box.y+box.h;
            uint32_t ink=i==p->focus?CV_CREAM:CV_ICE;
            uint32_t arrow=i==p->focus?CV_GOLD:CV_WATER;
            control_text(2*box.x+46,y,36,"<",3,arrow);
            control_text(460,y,267,i?"RIGHT STICK":"LEFT STICK",3,ink);
            control_text(793,y,277,p->labels[i],3,ink);
            control_text(2*(box.x+box.w)-46,y,36,">",3,arrow);
        }
    }
    const char *footer=v->page==FC_CONTROLS_TEST?(v->info->connected?"START ON THIS PAD / ESC   BACK":"ESC   BACK"):
        v->page==FC_CONTROLS_STICKS?"UP / DOWN   SELECT     LEFT / RIGHT   CHANGE     ENTER / A   NEXT     ESC / B   BACK":
        v->page==FC_CONTROLS_REMAP?(v->listening?"TILT DIRECTIONS ARE IN STICK MOVEMENT.    START / ESC   CANCEL":
            "ARROWS / D-PAD   MOVE    ENTER / A   SELECT    DEL / Y   UNMAP    ESC / B   BACK"):
        v->page==FC_CONTROLS_KEYBOARD?"ENTER / A   OK       ESC / B   BACK":
        v->page==FC_CONTROLS_HOME && v->follow_auto && v->info->count>1?
            "AUTO   USE THE D-PAD ON YOUR CONTROLLER    ENTER / A   SELECT    ESC / B   BACK":
        v->page==FC_CONTROLS_HOME?"ARROWS / D-PAD    ENTER / A   SELECT    ESC / B   BACK    START   LAUNCH FROM SETUP":
        "ARROWS / D-PAD    ENTER / A   SELECT    ESC / B   BACK";
    control_text(640,892,1078,footer,2,CV_BLUE);
}
