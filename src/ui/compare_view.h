/* Included by panel.c, like the other panels. The two sides of the
   comparison share one paused tick. Nothing here changes the window,
   the simulation clock, or the user's live resolution. */
enum compare_page { CMP_BAR, CMP_SETTINGS, CMP_PICTURE };
enum {
    CMP_ORIGINAL=64, CMP_HD, CMP_EDIT, CMP_SAVE, CMP_PAIR, CMP_DONE,
    CMP_SIZE, CMP_ASPECT, CMP_EFFECTS, CMP_BRIGHTNESS, CMP_FLASH,
    CMP_HIDE, CMP_ZOOM, CMP_UNDO, CMP_BACK, CMP_SWAP
};
typedef struct { int action; const char *name; } compare_item;
static const compare_item compare_bar[]={
    {CMP_ORIGINAL,"ORIGINAL"},{CMP_HD,"HD VIEW"},{CMP_EDIT,"SETTINGS"},
    {CMP_SAVE,"SAVE PNG"},{CMP_PAIR,"SAVE PAIR"},{CMP_DONE,"DONE"}
};
static const compare_item compare_settings[]={
    {CMP_SIZE,"RESOLUTION"},{CMP_ASPECT,"ASPECT RATIO"},{FC_EDIT_PRESET,"HD PRESET"},
    {FC_EDIT_HUD,"HUD"},{FC_EDIT_SHADOWS,"SHADOWS"},{FC_EDIT_FILTER,"FILTERING"},
    {FC_EDIT_UPSCALING,"UPSCALING"},{FC_EDIT_MSAA,"EDGES"},{CMP_EFFECTS,"PICTURE OPTIONS"},
    {CMP_ZOOM,"ZOOM"},{CMP_HIDE,"HIDE CONTROLS"},{CMP_UNDO,"UNDO EDITS"},{CMP_BACK,"BACK"}
};
static const compare_item compare_effects[]={
    {CMP_BRIGHTNESS,"BRIGHTNESS"},{CMP_FLASH,"SCREEN FLASH"},{FC_EDIT_GLOWS,"SOFT GLOWS"},
    {FC_EDIT_LIGHTS,"DYNAMIC LIGHTS"},{FC_EDIT_ACTORS,"UNIT LIGHTING"},
    {FC_EDIT_BARRIERS,"WALLS BLOCK LIGHT"},{FC_EDIT_FIRE,"SOFT FIRE EDGES"},{CMP_BACK,"BACK"}
};
typedef struct {
    fc_picture start,hd;
    int original,zoom,hidden,preview_only,trial;
    enum compare_page page;
    int focus,picker;
    const char *message;
} compare_state;
typedef struct {
    fc_picture picture;
    SDL_Surface *pixels;
    SDL_Texture *image;
    int unavailable;
    enum fc_texture_status coverage;
} compare_image;

/* Keep one original and the last two HD looks. Switching a view, zooming,
   navigating a list and saving a PNG never read back the window. */
static void free_comparison(compare_image *v){
    SDL_DestroyTexture(v->image);
    SDL_DestroySurface(v->pixels);
    *v=(compare_image){0};
}
static int same_picture(fc_picture a,fc_picture b){
    return a.height==b.height && a.aspect==b.aspect && a.look==b.look && a.texture==b.texture;
}
static compare_image *compare_get(SDL_Renderer *ren,compare_image frames[3],fc_picture pic){
    int slot=pic.height?1:0;
    if(frames[slot].pixels && same_picture(pic,frames[slot].picture))return frames+slot;
    if(slot && frames[2].pixels && same_picture(pic,frames[2].picture)){
        compare_image old=frames[1];frames[1]=frames[2];frames[2]=old;
        return frames+1;
    }
    compare_image next={.picture=pic};
    next.pixels=fc_scene_compare_frame(pic,&next.unavailable,&next.coverage);
    if(!next.pixels)return NULL;
    next.image=SDL_CreateTextureFromSurface(ren,next.pixels);
    if(!next.image || !SDL_SetTextureBlendMode(next.image,SDL_BLENDMODE_NONE)){
        free_comparison(&next);return NULL;
    }
    if(slot){
        free_comparison(frames+2);
        frames[2]=frames[1];
    }else free_comparison(frames);
    frames[slot]=next;
    return frames+slot;
}
static fc_picture compare_classic(const compare_state *c){
    return (fc_picture){.look=c->hd.look&FC_LOOK_COMFORT};
}
static const char *compare_file_label(fc_picture pic){
    if(!pic.height)return "classic";
    switch(fc_look_preset_index(pic.look,pic.texture)){
    case FC_PRESET_CLASSIC:return "hd-classic";
    case FC_PRESET_ENHANCED:return "enhanced";
    default:return "custom";
    }
}
static const char *compare_save(SDL_Renderer *ren,compare_image frames[3],const compare_state *c,int pair){
    compare_image *a=NULL,*b=NULL;
    if(pair || c->original)a=compare_get(ren,frames,compare_classic(c));
    if(pair || !c->original)b=compare_get(ren,frames,c->hd);
    if(pair && (!a || !b))return "PAIR UNAVAILABLE. TRY A LOWER SIZE.";
    if(!a){a=b;b=NULL;}
    if(!a || !fc_save_screenshots(a->pixels,compare_file_label(a->picture),
                b?b->pixels:NULL,b?compare_file_label(b->picture):NULL))
        return "SAVE FAILED. CHECK DISK SPACE AND ACCESS.";
    return pair?"PAIR SAVED IN OPENFCENGINE-SCREENSHOTS":"SAVED IN OPENFCENGINE-SCREENSHOTS";
}

static const compare_item *compare_menu(const compare_state *c,int *count){
    switch(c->page){
    case CMP_PICTURE:*count=SDL_arraysize(compare_effects);return compare_effects;
    case CMP_SETTINGS:*count=SDL_arraysize(compare_settings);return compare_settings;
    default:*count=SDL_arraysize(compare_bar);return compare_bar;
    }
}
static int compare_disabled(const compare_state *c,int action){
    if(action==FC_EDIT_BARRIERS)return !fc_light_receivers(c->hd.look);
    if(action==FC_EDIT_HUD)return c->hd.aspect==FC_RATIO_4_3;
    if(action==CMP_FLASH)return c->preview_only;
    return 0;
}
static const char *const compare_brightness[]={"-4","-3","-2","-1","DEFAULT","+1","+2","+3","+4"};
static int compare_options(int action){
    switch(action){
    case CMP_SIZE:return FC_RES_COUNT-1;
    case CMP_ASPECT:return FC_RATIO_COUNT;
    case FC_EDIT_PRESET:return 2;
    case FC_EDIT_UPSCALING:return FC_TEXTURE_CHOICES;
    case CMP_BRIGHTNESS:return SDL_arraysize(compare_brightness);
    default:return 0;
    }
}
static int compare_option(fc_picture pic,int action){
    switch(action){
    case CMP_SIZE:return pic.height-1;
    case CMP_ASPECT:return pic.aspect;
    case FC_EDIT_PRESET:return fc_look_preset_index(pic.look,pic.texture);
    case FC_EDIT_UPSCALING:return fc_texture_choice_index(pic.texture);
    case CMP_BRIGHTNESS:return fc_brightness(pic.look)+FC_BRIGHT_STEPS;
    default:return -1;
    }
}
static const char *compare_option_name(int action,int index){
    switch(action){
    case CMP_SIZE:return resolution[index+1];
    case CMP_ASPECT:return ratios[index];
    case FC_EDIT_PRESET:return index==FC_PRESET_ENHANCED?"ENHANCED":"CLASSIC";
    case FC_EDIT_UPSCALING:return fc_panel_texture_name(fc_texture_choices[index]);
    case CMP_BRIGHTNESS:return compare_brightness[index];
    default:return NULL;
    }
}
static void compare_choose(compare_state *c,int action,int index){
    fc_picture *p=&c->hd;
    switch(action){
    case CMP_SIZE:p->height=index+1;break;
    case CMP_ASPECT:p->aspect=index;break;
    case FC_EDIT_PRESET:
        p->look=(p->look&FC_LOOK_COMFORT)|(index==FC_PRESET_ENHANCED?FC_LOOK_ENHANCED:FC_LOOK_CLASSIC);
        p->texture=fc_look_default_texture(p->look);
        break;
    case FC_EDIT_UPSCALING:p->texture=fc_texture_choices[index];break;
    case CMP_BRIGHTNESS:p->look=fc_with_brightness(p->look,index-FC_BRIGHT_STEPS);break;
    }
    if(p->texture)c->trial=p->texture;
}
static const char *compare_value(const compare_state *c,int action){
    switch(action){
    case CMP_SIZE:case CMP_ASPECT:case CMP_BRIGHTNESS:
        return compare_option_name(action,compare_option(c->hd,action));
    case CMP_FLASH:return c->hd.look&FC_LOOK_DIM_FLASH?"REDUCED":"NORMAL";
    case CMP_ZOOM:return c->zoom?"3X":"1X";
    default:return action>=CMP_ORIGINAL?NULL:look_value(c->hd.look,c->hd.texture,action);
    }
}

/* All button bounds use the 640 x 480 panel grid. The settings drawer
   sits at the left of the window, keeping the centre of wide shots clear. */
static SDL_Rect compare_box(const compare_state *c,int i,int count){
    if(c->picker>=0)return (SDL_Rect){20,234-17*count+i*34,248,29};
    if(c->page==CMP_BAR){
        static const int x[]={12,115,209,321,426,541,632};
        return (SDL_Rect){x[i],432,x[i+1]-x[i]-5,28};
    }
    return (SDL_Rect){14,234-count*15+30*i,264,26};
}
static const char *compare_hint(const compare_state *c,const compare_image *v,int action,
                                char *pair,size_t capacity){
    if(c->message)return c->message;
    int pad=panel_pad_hints && fc_pad_connected();
    if(action==CMP_PAIR){
        /* Even from Original, show what the other file will contain. */
        FcDisplayPixels size=fc_hd_target(c->hd.height,c->hd.aspect);
        snprintf(pair,capacity,"%sORIGINAL + %s %dX%d",pad?"":"SHIFT+P   ",
                 fc_look_preset(c->hd.look,c->hd.texture),size.w,size.h);
        return pair;
    }
    if(action==CMP_SAVE)return pad?"SAVE THIS VIEW WITHOUT CONTROLS OR ZOOM":
                                   "P   SAVE THIS VIEW WITHOUT CONTROLS OR ZOOM";
    if(action==CMP_EDIT)return "CHANGE HD SIZE, ASPECT AND EFFECTS";
    if(action==CMP_DONE)return c->preview_only?"RETURN WITHOUT CHANGING THE GAME":"KEEP EFFECTS. YOUR DISPLAY SIZE STAYS THE SAME.";
    if(v->unavailable&FC_LOOK_AA)return "4X MSAA UNAVAILABLE";
    if(v->unavailable)return "SOME EFFECTS UNAVAILABLE HERE";
    if(v->coverage==FC_TEXTURE_UNAVAILABLE)return "NO MATCHING TEXTURES IN THIS VIEW";
    if(v->coverage==FC_TEXTURE_PARTIAL)return "SOME TEXTURES USE ORIGINAL ART";
    if(c->zoom)return "3X ZOOM    PHOTOS KEEP THE FULL VIEW";
    if(pad)return "D-PAD   MOVE      A   SELECT      B   DONE";
    return "TAB   SWITCH     SPACE   HIDE     Z   ZOOM";
}
static void compare_draw_controls(const compare_state *c,const compare_image *v){
    int n;
    const compare_item *items=compare_menu(c,&n);
    int action=c->focus<0?0:items[c->focus].action;
    const fc_picture *pic=&v->picture;
    char title[68];
    const char *name=pic->height?fc_look_preset(pic->look,pic->texture):"ORIGINAL";
    snprintf(title,sizeof title,"%s   %dX%d   %s",name,v->pixels->w,v->pixels->h,
             aspect_name(pic->height,pic->aspect));
    if(c->page==CMP_BAR){
        rect(10,808,1260,126,CV_INK);
        rect(10,808,1260,2,CV_LINE);
        control_text(285,836,520,title,3,CV_WATER);
        char pair[68];
        control_text(900,836,698,compare_hint(c,v,action,pair,sizeof pair),2,c->message?CV_GOLD:CV_ICE);
        for(int i=0;i<n;i++){
            SDL_Rect b=compare_box(c,i,n);
            control_button(b,items[i].name,i==c->focus,0);
            if(items[i].action==(c->original?CMP_ORIGINAL:CMP_HD))
                rect(2*b.x+14,2*(b.y+b.h)-6,2*b.w-28,5,CV_GOLD);
        }
        return;
    }
    int picking=c->picker>=0;
    int rows=picking?compare_options(action)+1:n;
    SDL_Rect first=compare_box(c,0,rows),last=compare_box(c,rows-1,rows);
    int y=2*first.y-68,bottom=2*(last.y+last.h);
    rect(11,y,562,bottom-y+80,CV_INK);
    rect(11,y,562,2,CV_LINE);
    rect(11,bottom+78,562,2,CV_LINE);
    control_text(292,y+34,532,picking?items[c->focus].name:
                 c->page==CMP_SETTINGS?"HD VIEW":"PICTURE OPTIONS",3,CV_WATER);
    for(int i=0;i<rows;i++){
        SDL_Rect box=compare_box(c,i,rows);
        if(picking){
            const char *label=i==rows-1?"BACK":compare_option_name(action,i);
            control_button(box,label,i==c->picker,0);
            if(i==compare_option(c->hd,action))choice_check(2*box.x+25,2*box.y+box.h);
        }else{
            int id=items[i].action;
            picture_button(box,items[i].name,compare_value(c,id),i==c->focus,
                           compare_disabled(c,id),compare_options(id));
        }
    }
    const char *hint=c->message?c->message:
        action==CMP_FLASH?"SCREEN FLASH CHANGES ON RESUME":
        action==CMP_SIZE || action==CMP_ASPECT?"PHOTO SIZE ONLY. WINDOW STAYS THE SAME.":
        action==CMP_HIDE?"CLICK OR PRESS A KEY TO SHOW CONTROLS":
        action==CMP_ZOOM?"PHOTOS KEEP THE FULL VIEW":
        c->preview_only?"PREVIEW ONLY. YOUR SETTINGS STAY THE SAME.":
        "DONE KEEPS YOUR HD EFFECTS";
    control_text(292,bottom+23,542,title,2,CV_WATER);
    control_text(292,bottom+54,542,hint,2,CV_GOLD);
}

static SDL_Rect compare_bounds(enum compare_page page,int w,int h){
    SDL_Rect fit=panel_rect(w,h);
    if(page!=CMP_BAR)fit.x=0;
    return fit;
}
static int compare_paint(SDL_Renderer *ren,const compare_state *c,const compare_image *v){
    int w,h;
    if(!SDL_GetCurrentRenderOutputSize(ren,&w,&h) || w<2 || h<2)return 0;
    int x=v->pixels->w,y=v->pixels->h;
    float scale=SDL_min(w/(float)x,h/(float)y);
    SDL_FRect box={(w-x*scale)/2,(h-y*scale)/2,x*scale,y*scale};
    SDL_FRect crop={x/3.f,y/3.f,x/3.f,y/3.f};
    SDL_ScaleMode filter=c->zoom || c->original?SDL_SCALEMODE_NEAREST:SDL_SCALEMODE_LINEAR;
    if(!SDL_SetTextureScaleMode(v->image,filter) || !SDL_SetRenderDrawColor(ren,0,0,0,255) ||
       !SDL_RenderClear(ren) || !SDL_RenderTexture(ren,v->image,c->zoom?&crop:NULL,&box))return 0;
    if(!c->hidden){
        SDL_Rect bounds=compare_bounds(c->page,w,h);
        if(!panel_canvas(ren,&bounds))return 0;
        ui.failed=0;
        compare_draw_controls(c,v);
        if(ui.failed)return 0;
    }
    return SDL_RenderPresent(ren);
}
static int compare_hit(const compare_state *c,SDL_Window *win,float x,float y,int count){
    int lw,lh,rw,rh;
    if(!SDL_GetWindowSize(win,&lw,&lh) ||
       !SDL_GetCurrentRenderOutputSize(SDL_GetRenderer(win),&rw,&rh))return -1;
    SDL_Rect fit=compare_bounds(c->page,rw,rh);
    SDL_Point point={fc_menu_cell(x,lw,rw,fit.x,fit.w,640),fc_menu_cell(y,lh,rh,fit.y,fit.h,480)};
    for(int i=0;i<count;i++){
        SDL_Rect box=compare_box(c,i,count);
        if(SDL_PointInRect(&point,&box))return i;
    }
    return -1;
}

static int compare_shortcut(const SDL_KeyboardEvent *key){
    switch(key->scancode){
    case SDL_SCANCODE_1:return CMP_ORIGINAL;
    case SDL_SCANCODE_2:return CMP_HD;
    case SDL_SCANCODE_P:return key->mod&SDL_KMOD_SHIFT?CMP_PAIR:CMP_SAVE;
    case SDL_SCANCODE_D:return CMP_EDIT;
    case SDL_SCANCODE_Z:return CMP_ZOOM;
    case SDL_SCANCODE_SPACE:return CMP_HIDE;
    case SDL_SCANCODE_R:return CMP_UNDO;
    case SDL_SCANCODE_V:return CMP_SWAP;
    case SDL_SCANCODE_H:return FC_EDIT_HUD;
    case SDL_SCANCODE_S:return FC_EDIT_SHADOWS;
    case SDL_SCANCODE_T:return FC_EDIT_FILTER;
    case SDL_SCANCODE_X:return FC_EDIT_UPSCALING;
    case SDL_SCANCODE_M:return FC_EDIT_MSAA;
    case SDL_SCANCODE_G:return FC_EDIT_GLOWS;
    case SDL_SCANCODE_L:return FC_EDIT_LIGHTS;
    case SDL_SCANCODE_U:return FC_EDIT_ACTORS;
    case SDL_SCANCODE_B:return FC_EDIT_BARRIERS;
    case SDL_SCANCODE_F:return FC_EDIT_FIRE;
    default:return 0;
    }
}
static void compare_leave_page(compare_state *c){
    if(c->picker>=0)c->picker=-1;
    else if(c->page==CMP_PICTURE){
        c->page=CMP_SETTINGS;
        c->focus=0;
        for(int i=0;i<(int)SDL_arraysize(compare_settings);i++)
            if(compare_settings[i].action==CMP_EFFECTS)c->focus=i;
    }else{
        c->page=CMP_BAR;
        c->focus=-1;
    }
}
static void compare_move(const compare_state *c,int *focus,const compare_item *items,int n,int dir){
    if(*focus<0)*focus=dir<0?0:n-1;
    do *focus=(*focus+n+dir)%n;
    while(c->picker<0 && compare_disabled(c,items[*focus].action));
}
/* Pickers use explicit choices. Clicking one half of a control never
   silently reverses the order. Hover changes focus only. */
static int compare_input(compare_state *c,SDL_Window *win,const SDL_Event *e){
    int n;
    const compare_item *items=compare_menu(c,&n);
    int picking=c->picker>=0;
    int action=picking?items[c->focus].action:0;
    if(picking)n=compare_options(action)+1;
    int *focus=picking?&c->picker:&c->focus;
    if(e->type==SDL_EVENT_MOUSE_WHEEL){
        if(!c->hidden && e->wheel.integer_y){
            int dir=e->wheel.integer_y>0?-1:1;
            compare_move(c,focus,items,n,e->wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-dir:dir);
        }
        return 0;
    }else if(e->type==SDL_EVENT_MOUSE_MOTION || e->type==SDL_EVENT_MOUSE_BUTTON_DOWN){
        if(c->hidden)return e->type==SDL_EVENT_MOUSE_BUTTON_DOWN?CMP_HIDE:0;
        if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN){
            if(e->button.button==SDL_BUTTON_RIGHT)return c->page==CMP_BAR?CMP_DONE:CMP_BACK;
            if(e->button.button!=SDL_BUTTON_LEFT)return 0;
        }
        int move=e->type==SDL_EVENT_MOUSE_MOTION;
        int i=compare_hit(c,win,move?e->motion.x:e->button.x,move?e->motion.y:e->button.y,n);
        if(i<0)return move?0:c->page==CMP_BAR?CMP_HIDE:CMP_BACK;
        if(!picking && compare_disabled(c,items[i].action))return 0;
        *focus=i;
        if(move)return 0;
    }else if(e->type==SDL_EVENT_KEY_DOWN && !e->key.repeat && !panel_alt_shortcut(&e->key)){
        SDL_Scancode k=e->key.scancode;
        if(k==SDL_SCANCODE_ESCAPE)return c->page==CMP_BAR?CMP_DONE:CMP_BACK;
        if(!picking){
            if(k==SDL_SCANCODE_TAB)return c->original?CMP_HD:CMP_ORIGINAL;
            int shortcut=compare_shortcut(&e->key);
            if(shortcut)return compare_disabled(c,shortcut)?0:shortcut;
        }
        if(c->hidden)return CMP_HIDE;
        if(k==SDL_SCANCODE_UP || k==SDL_SCANCODE_DOWN || k==SDL_SCANCODE_LEFT || k==SDL_SCANCODE_RIGHT){
            int dir=k==SDL_SCANCODE_DOWN || k==SDL_SCANCODE_RIGHT?1:-1;
            compare_move(c,focus,items,n,dir);
            return 0;
        }
        if(k!=SDL_SCANCODE_RETURN && k!=SDL_SCANCODE_KP_ENTER)return 0;
        if(*focus<0)return CMP_DONE;
    }else return 0;
    if(picking){
        if(*focus!=n-1)compare_choose(c,action,*focus);
        return CMP_BACK;
    }
    action=items[*focus].action;
    if(compare_options(action)){
        c->picker=SDL_max(0,compare_option(c->hd,action));
        fc_panel_click();
        return 0;
    }
    return action;
}

static void compare_change(compare_state *c,const compare_image *v,int action,int dir){
    switch(action){
    case CMP_ORIGINAL:case CMP_HD:
        c->original=action==CMP_ORIGINAL;c->page=CMP_BAR;c->focus=-1;break;
    case CMP_EDIT:
        c->hidden=c->original=0;c->page=CMP_SETTINGS;c->focus=0;break;
    case CMP_EFFECTS:c->page=CMP_PICTURE;c->focus=0;break;
    case CMP_BACK:compare_leave_page(c);break;
    case CMP_ZOOM:c->zoom=!c->zoom;break;
    case CMP_HIDE:c->hidden=!c->hidden;break;
    case CMP_UNDO:
        c->hd=c->start;
        c->trial=c->hd.texture?c->hd.texture:FC_TEXTURE_4X;
        c->message="STARTING SETTINGS RESTORED";
        break;
    case CMP_FLASH:c->hd.look^=FC_LOOK_DIM_FLASH;break;
    default:
        c->original=0;
        if(action==CMP_SWAP)c->hd.texture=c->hd.texture?FC_TEXTURE_ORIGINAL:c->trial;
        else fc_look_adjust(action,dir,v->unavailable,&c->hd.look,&c->hd.texture);
        if(c->hd.texture)c->trial=c->hd.texture;
        break;
    }
}

static int compare_loop(int *look,int *texture,int replay,int (*abort_check)(void *)){
    SDL_Window *win=fc_game_window();
    SDL_Renderer *ren=win?SDL_GetRenderer(win):NULL;
    fc_picture start={.look=*look,.texture=*texture};
    if(active || backdrop.inspecting || !ren || !fc_scene_compare_start(&start.height,&start.aspect))return -1;
    /* A player who has never enabled HD can still capture the Enhanced
       preset. Their first comparison must not opt them into HD play. */
    compare_state c={.original=!start.height,.preview_only=replay || !start.height,.focus=-1,.picker=-1};
    if(!start.height){
        start.height=FC_RES_1080;
        start.aspect=FC_RATIO_16_9;
        if(fc_look_preset_index(start.look,start.texture)==FC_PRESET_CLASSIC)
            fc_look_switch(&start.look,&start.texture);
    }
    c.start=c.hd=start;
    c.trial=start.texture?start.texture:FC_TEXTURE_4X;
    compare_image frames[3]={0};
    int old=SDL_CursorVisible(),result=0,pad=fc_pad_connected(),redraw=1;
    Uint8 red,green,blue,alpha;
    SDL_GetRenderDrawColor(ren,&red,&green,&blue,&alpha);
    compare_state last=c;
    compare_image *view=NULL;
    while(!fc_window_close_requested() && (!abort_check || abort_check(NULL)>=0)){
        if(redraw){
            int first=!view;
            fc_picture pic=c.original?compare_classic(&c):c.hd;
            compare_image *next=compare_get(ren,frames,pic);
            if(!next){
                if(!view){result=-1;break;}
                c=last;
                c.message="VIEW UNAVAILABLE. TRY A LOWER SIZE.";
                c.hidden=0;
            }else view=next;
            if(c.hidden)SDL_HideCursor();else SDL_ShowCursor();
            if(!compare_paint(ren,&c,view)){result=-1;break;}
            if(first || !same_picture(last.hd,c.hd) || last.original!=c.original || last.hidden!=c.hidden || last.zoom!=c.zoom)
                fprintf(stderr,"appearance inspect=%d hidden=%d zoom=%d focus=%d texture=%d original=%d\n",
                        c.hd.look,c.hidden,c.zoom,c.focus,c.hd.texture,c.original);
            last=c;
            redraw=0;
        }
        fc_pad_pump(FC_PAD_PANEL);
        if(pad!=fc_pad_connected()){
            pad=fc_pad_connected();
            if(!pad)panel_pad_hints=0;
            redraw=1;
        }
        if(drive_panel && !drive_panel())break;
        SDL_Event e;
        if(!panel_wait(&e))continue;
        if(panel_hint_change(&e))redraw=1;
        if(e.type==SDL_EVENT_QUIT || e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED){
            hle_post_message(hle_first_hwnd(),0x10,0,0);break;
        }
        if(e.type==SDL_EVENT_WINDOW_RESIZED || e.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
           e.type==SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED || e.type==SDL_EVENT_WINDOW_EXPOSED ||
           e.type==SDL_EVENT_WINDOW_RESTORED)redraw=1;
        int action=compare_input(&c,win,&e);
        if(!action && c.focus==last.focus && c.picker==last.picker)continue;
        c.message=NULL;
        redraw=1;
        if(!action)continue;
        fc_panel_click();
        if(action==CMP_DONE){
            if(!c.preview_only){*look=c.hd.look;*texture=c.hd.texture;}
            result=1;
            break;
        }
        if(action==CMP_SAVE || action==CMP_PAIR){
            c.message=compare_save(ren,frames,&c,action==CMP_PAIR);
            c.hidden=0;
        }else compare_change(&c,view,action,e.type==SDL_EVENT_KEY_DOWN && (e.key.mod&SDL_KMOD_SHIFT)?-1:1);
    }
    if(old)SDL_ShowCursor();else SDL_HideCursor();
    SDL_SetRenderDrawColor(ren,red,green,blue,alpha);
    for(int i=0;i<3;i++)free_comparison(frames+i);
    fc_pad_pump(FC_PAD_OFF);
    fprintf(stderr,"appearance comparison %s look=%d texture=%d\n",
            result<0?"failed":result?"keep":"cancel",*look,*texture);
    return result;
}
int fc_panel_compare(int *look,int *texture){
    return compare_loop(look,texture,0,NULL);
}
int fc_panel_compare_replay(int look,int texture,int (*abort_check)(void *)){
    int result=compare_loop(&look,&texture,1,abort_check);
    fc_scene_prepare_textures();
    return result;
}
