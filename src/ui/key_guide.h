#ifndef FC_KEY_GUIDE_H
#define FC_KEY_GUIDE_H

#include <stdint.h>
#include <stdio.h>
#include "key_import.h"

typedef struct fc_key_guide {
    char name[2][FC_KEY_ROWS][16];
    unsigned players,shared[2];
} fc_key_guide;

/* Keyboard bindings are Win32 virtual keys. Keep labels in the panel
 * alphabet even for punctuation, and distinguish the numeric keypad. */
static inline void fc_key_name(char out[16],uint32_t type,uint32_t code){
    static const char *const keys[256]={
        [0x01]="MOUSE LEFT", [0x02]="MOUSE RIGHT", [0x04]="MOUSE MIDDLE",
        [0x08]="BACKSPACE", [0x09]="TAB", [0x0d]="ENTER",
        [0x10]="SHIFT", [0x11]="CTRL", [0x12]="ALT", [0x13]="PAUSE",
        [0x14]="CAPS LOCK", [0x1b]="ESC", [0x20]="SPACE",
        [0x21]="PAGE UP", [0x22]="PAGE DOWN", [0x23]="END", [0x24]="HOME",
        [0x25]="LEFT", [0x26]="UP", [0x27]="RIGHT", [0x28]="DOWN",
        [0x2c]="PRINT SCREEN", [0x2d]="INSERT", [0x2e]="DELETE", [0x2f]="HELP",
        [0x5d]="MENU",
        [0x6a]="NUM MULTIPLY", [0x6b]="NUM PLUS", [0x6d]="NUM MINUS",
        [0x6e]="NUM DECIMAL", [0x6f]="NUM DIVIDE",
        [0x90]="NUM LOCK", [0x91]="SCROLL LOCK",
        [0xa0]="LEFT SHIFT", [0xa1]="RIGHT SHIFT", [0xa2]="LEFT CTRL",
        [0xa3]="RIGHT CTRL", [0xa4]="LEFT ALT", [0xa5]="RIGHT ALT",
        [0xba]="SEMICOLON", [0xbb]="EQUALS", [0xbc]="COMMA", [0xbd]="MINUS",
        [0xbe]="PERIOD", [0xbf]="SLASH", [0xc0]="GRAVE",
        [0xdb]="LEFT BRACKET", [0xdc]="BACKSLASH", [0xdd]="RIGHT BRACKET",
        [0xde]="APOSTROPHE"
    };
    if(type==1 && code<=16)snprintf(out,16,"JOY BUTTON %u",(unsigned)code);
    else if(type==1 && code>=18 && code<=21){
        static const char *const direction[]={"JOY LEFT","JOY RIGHT","JOY UP","JOY DOWN"};
        snprintf(out,16,"%s",direction[code-18]);
    }else if(type)snprintf(out,16,"%s",type==1?"JOYSTICK":"OTHER DEVICE");
    else if((code>='A' && code<='Z') || (code>='0' && code<='9')){
        out[0]=(char)code;
        out[1]=0;
    }else if(code>=0x60 && code<=0x69)snprintf(out,16,"NUM %u",(unsigned)(code-0x60));
    else if(code>=0x70 && code<=0x87)snprintf(out,16,"F%u",(unsigned)(code-0x70+1));
    else if(code<256 && keys[code])snprintf(out,16,"%s",keys[code]);
    else snprintf(out,16,"VK %lu",(unsigned long)code);
}

/* Index the rows by physical key. Either Ctrl key reaches a generic Ctrl
   binding, but left and right bindings alone do not overlap. Multiple
   actions may share a key. Mark every row and count each key once. */
static inline unsigned fc_key_guide_fill(fc_key_guide *guide,unsigned players,
                                         const fc_key_binding keys[2][FC_KEY_ROWS]){
    guide->players=players;
    guide->shared[0]=guide->shared[1]=0;
    for(unsigned p=0;p<players;p++)for(unsigned i=0;i<FC_KEY_ROWS;i++)
        fc_key_name(guide->name[p][i],keys[p][i].type,keys[p][i].code);
    if(players!=2)return 0;
    uint16_t rows[2][256]={0};
    for(unsigned p=0;p<2;p++)for(unsigned i=0;i<FC_KEY_ROWS;i++){
        uint32_t vk=keys[p][i].code;
        if(keys[p][i].type || !vk || vk>255)continue;
        if(vk==0x10 || vk==0x11){
            vk=vk==0x10?0xa0:0xa2;
            rows[p][vk+1]|=1u<<i;
        }
        rows[p][vk]|=1u<<i;
    }
    unsigned count=0;
    for(unsigned vk=1;vk<256;vk++)if(rows[0][vk] && rows[1][vk]){
        guide->shared[0]|=rows[0][vk];
        guide->shared[1]|=rows[1][vk];
        count++;
    }
    return count;
}

static inline void fc_key_caption(char text[96],unsigned players,const fc_key_source source[2]){
    static const char *const label[]={
        "LOADED","MISSING - DEFAULTS","EMPTY - DEFAULTS","NO ROWS - DEFAULTS",
        "INCOMPLETE - DEFAULTS","INVALID - DEFAULTS","READ ERROR - DEFAULTS"
    };
    if(!source)snprintf(text,96,"%s",players==2?"CURRENT BINDINGS":"CURRENT PLAYER ONE BINDINGS");
    else if(source[0]==FC_KEYS_MISSING)snprintf(text,96,"CONTROLS.TXT UNAVAILABLE    /    USING DEFAULT KEYS");
    else if(source[0]==FC_KEYS_EMPTY)snprintf(text,96,"EMPTY CONTROLS.TXT    /    USING DEFAULT KEYS");
    else if(players==2)snprintf(text,96,"CONTROLS.TXT    P1 %s    /    P2 %s",label[source[0]],label[source[1]]);
    else snprintf(text,96,"PLAYER ONE    /    CONTROLS.TXT %s",label[source[0]]);
}

/* Each column reads downward. Indices address the live player binding
 * pairs, before the game converts the published actions to actor input. */
static inline void fc_key_guide_row(int display_index,int *binding_index,const char **action){
    static const struct { int index; const char *name; } rows[]={
        {0,"MOVE FORWARD"}, {1,"MOVE BACKWARD"}, {3,"TURN LEFT"}, {2,"TURN RIGHT"},
        {10,"STRAFE LEFT"}, {11,"STRAFE RIGHT"}, {7,"JUMP"},
        {4,"FIRE GUN"}, {12,"FIRE HEAVY"}, {6,"FIRE SPECIAL"}, {5,"ACTION"},
        {13,"CHANGE TARGET"}, {9,"CAMERA"}, {8,"MAP"}
    };
    int valid=(unsigned)display_index<sizeof rows/sizeof rows[0];
    if(binding_index)*binding_index=valid?rows[display_index].index:-1;
    if(action)*action=valid?rows[display_index].name:"";
}

#endif
