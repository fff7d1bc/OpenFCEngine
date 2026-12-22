#ifndef FC_NATIVE_INITIAL_CONTROLS_H
#define FC_NATIVE_INITIAL_CONTROLS_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* All addresses belong to the zeroed little-endian player image. In
   particular, shared device names point into the front-end label slots,
   never into a host string or another copy of the same word. */
static inline unsigned char *fc_ci_at(unsigned char *image, unsigned address) {
    return image + (address - 0x400000u);
}
static inline void fc_ci_word(unsigned char *image, unsigned address, uint32_t value) {
    memcpy(fc_ci_at(image,address),&value,sizeof value);
}

#define FC_CI_SLOT(address,limit,literal) do { \
    _Static_assert(sizeof(literal)<=(limit)-(address),"control text exceeds its slot"); \
    memcpy(fc_ci_at(image,(address)),(literal),sizeof(literal)); \
} while (0)

enum {
    FC_CI_KEYBOARD_NAME=0x486574, FC_CI_UNKNOWN_NAME=0x48676c,
    FC_CI_SEPARATOR=0x48af84,
    FC_CI_KEY_NAMES=0x48b2e8, FC_CI_DEVICE_NAMES=0x48b488,
    FC_CI_PAD_NAMES=0x48b498, FC_CI_UNKNOWN=0x48b540
};

static inline void fc_ci_services(unsigned char *image) {
    /* DirectInput nominal force ranges up to 10000. Release restores
       the same initial level. These three messages go to the debugger. */
    fc_ci_word(image,0x4897c0,7500);
    FC_CI_SLOT(0x4897c4,0x4897fc,"DirectInput could not enable force feedback.\n");
    FC_CI_SLOT(0x4897fc,0x48981c,"Force feedback is available.\n");
    FC_CI_SLOT(0x48981c,0x48983c,"Releasing input devices.\n");

    *fc_ci_at(image,0x489920)=1; /* hardware display initially available */
    fc_ci_word(image,0x489924,0x48aedc);
    *fc_ci_at(image,0x489928)=1; /* legacy display driver flag */
    FC_CI_SLOT(0x48aedc,0x48aef0,"Normal Window Class");
    FC_CI_SLOT(0x48aef0,0x48af2c,"DirectDraw can't use this mode. Try another resolution.");
    FC_CI_SLOT(0x48af2c,0x48af34,"Display");
    FC_CI_SLOT(0x48af34,0x48af38,"bmp");
    FC_CI_SLOT(0x48af38,0x48af4c,"Check febmp.bin.");
    FC_CI_SLOT(0x48af4c,0x48af60,"Image unavailable");
    /* Repeat registrations need a distinct internal class. The special
       title is a separate, case-sensitive display policy discriminator. */
    FC_CI_SLOT(0x48af60,0x48af68,"OFC2");
    FC_CI_SLOT(0x48af68,0x48af78,"Thrash Window");

    FC_CI_SLOT(0x48af78,FC_CI_SEPARATOR,"ExitThread");
    FC_CI_SLOT(FC_CI_SEPARATOR,0x48af88,"\\");
    FC_CI_SLOT(0x48af88,0x48af98,"AsyncReadWait");
    FC_CI_SLOT(0x48b2d8,FC_CI_KEY_NAMES,"GlblData");
    FC_CI_SLOT(0x48b758,0x48b760,"%s: %c");
    FC_CI_SLOT(0x48b760,0x48b768,"%s: %s");
    FC_CI_SLOT(0x48b768,0x48b778,"controls.txt");
    FC_CI_SLOT(0x48b778,0x48b780,"wt");
}

enum {
    FC_CI_BACK=8, FC_CI_TAB=9, FC_CI_CTRL=17, FC_CI_ALT=18, FC_CI_ESC=27,
    FC_CI_SPACE=32, FC_CI_PAGE_UP=33, FC_CI_PAGE_DOWN=34, FC_CI_END=35,
    FC_CI_HOME=36, FC_CI_LEFT=37, FC_CI_UP=38, FC_CI_RIGHT=39, FC_CI_DOWN=40,
    FC_CI_INSERT=45, FC_CI_DELETE=46, FC_CI_HELP=47, FC_CI_MENU=93,
    FC_CI_NUM0=96, FC_CI_MUL=106, FC_CI_ADD=107, FC_CI_SUB=109,
    FC_CI_DOT=110, FC_CI_DIV=111, FC_CI_F1=112, FC_CI_LSHIFT=160,
    FC_CI_RSHIFT=161, FC_CI_LCTRL=162, FC_CI_RCTRL=163
};

/* A controls.txt row carries a device and a code. The name lookup uses
   the same pair layout with a token pointer in place of the device. */
static inline void fc_ci_pair(unsigned char *image, unsigned address,
                              unsigned kind, unsigned code) {
    fc_ci_word(image,address,kind);
    fc_ci_word(image,address+4,code);
}

static inline void fc_ci_presets(unsigned char *image) {
    /* This is storage order. The action poller uses a different order.
       The fifteenth pair in each fallback record is reserved and zero. */
    enum {
        forward, backward, turn_right, turn_left, gun, use, special, jump,
        map, camera, step_left, step_right, heavy, target
    };
    fc_ci_pair(image,0x48af98,0,'P');
    fc_ci_pair(image,0x48afa0,0,FC_CI_ESC); /* shared by both players */
    fc_ci_word(image,0x48afa8,FC_CI_KEYBOARD_NAME);
    fc_ci_word(image,0x48afac,0x48b2a0);
    fc_ci_word(image,0x48afb0,0x48b290);
    fc_ci_word(image,0x48afb4,3);
    FC_CI_SLOT(0x48b290,0x48b2a0,"Gamepad:Sega");
    FC_CI_SLOT(0x48b2a0,0x48b2b0,"Gamepad:Sony");

    /* Each player has a keyboard preset and two joystick presets.
       Live preview overrides for player one belong to the importer. */
    for (unsigned player=0;player<2;player++) {
        unsigned keyboard=0x48afb8+player*3*120;
        fc_ci_pair(image,keyboard+8*forward,0,FC_CI_NUM0+8);
        fc_ci_pair(image,keyboard+8*backward,0,FC_CI_NUM0+5);
        fc_ci_pair(image,keyboard+8*turn_right,0,FC_CI_NUM0+6);
        fc_ci_pair(image,keyboard+8*turn_left,0,FC_CI_NUM0+4);
        fc_ci_pair(image,keyboard+8*gun,0,player?FC_CI_MUL:FC_CI_SPACE);
        fc_ci_pair(image,keyboard+8*use,0,player?FC_CI_NUM0:FC_CI_NUM0+2);
        fc_ci_pair(image,keyboard+8*special,0,player?FC_CI_ADD:FC_CI_CTRL);
        fc_ci_pair(image,keyboard+8*jump,0,player?FC_CI_DIV:'Z');
        fc_ci_pair(image,keyboard+8*map,0,player?FC_CI_NUM0+2:'M');
        fc_ci_pair(image,keyboard+8*camera,0,player?FC_CI_DOT:FC_CI_TAB);
        fc_ci_pair(image,keyboard+8*step_left,0,FC_CI_NUM0+7);
        fc_ci_pair(image,keyboard+8*step_right,0,FC_CI_NUM0+9);
        fc_ci_pair(image,keyboard+8*heavy,0,player?FC_CI_SUB:FC_CI_ALT);
        fc_ci_pair(image,keyboard+8*target,0,player?FC_CI_NUM0+1:FC_CI_NUM0);
        for (unsigned alternate=0;alternate<2;alternate++) {
            unsigned pad=keyboard+120*(1+alternate);
            fc_ci_pair(image,pad+8*forward,1,20);
            fc_ci_pair(image,pad+8*backward,1,21);
            fc_ci_pair(image,pad+8*turn_right,1,19);
            fc_ci_pair(image,pad+8*turn_left,1,18);
            fc_ci_pair(image,pad+8*gun,1,alternate?1:0);
            fc_ci_pair(image,pad+8*use,1,alternate?7:4);
            fc_ci_pair(image,pad+8*special,1,2);
            fc_ci_pair(image,pad+8*jump,1,3);
            fc_ci_pair(image,pad+8*map,1,8);
            fc_ci_pair(image,pad+8*camera,1,9);
            fc_ci_pair(image,pad+8*step_left,1,alternate?4:6);
            fc_ci_pair(image,pad+8*step_right,1,alternate?5:7);
            fc_ci_pair(image,pad+8*heavy,1,alternate?0:1);
            fc_ci_pair(image,pad+8*target,1,alternate?6:5);
        }
    }
    for (unsigned key=0;key<6;key++)
        *fc_ci_at(image,0x48b288+key)=(unsigned char)(FC_CI_F1+key);
}

#undef FC_CI_SLOT

/* Pack the input grammar backwards on four-byte boundaries, while
   appending lookup rows in parse order. Labels are exact file tokens.
   Both devices share the same four direction strings. */
static inline unsigned fc_ci_token(unsigned char *image, unsigned *cursor,
                                   const char *token) {
    unsigned size=(unsigned)strlen(token)+1;
    *cursor-=(size+3u)&~3u;
    memcpy(fc_ci_at(image,*cursor),token,size);
    return *cursor;
}
static inline void fc_ci_key(unsigned char *image, unsigned *cursor,
                             unsigned *row, const char *token, unsigned code) {
    fc_ci_pair(image,*row,fc_ci_token(image,cursor,token),code);
    *row+=8;
}
static inline void fc_ci_names(unsigned char *image) {
    unsigned cursor=0x48b758, key=FC_CI_KEY_NAMES;
    char name[16];
    static const struct { const char *token; unsigned code; } directions[]={
        {"Left",FC_CI_LEFT},{"Right",FC_CI_RIGHT},{"Up",FC_CI_UP},{"Down",FC_CI_DOWN}
    };
    for (unsigned i=0;i<4;i++) {
        unsigned label=fc_ci_token(image,&cursor,directions[i].token);
        fc_ci_pair(image,key,label,directions[i].code);
        fc_ci_pair(image,FC_CI_PAD_NAMES+8*i,label,18+i);
        key+=8;
    }
    for (unsigned n=0;n<10;n++) {
        snprintf(name,sizeof name,"NumPad%u",n);
        fc_ci_key(image,&cursor,&key,name,FC_CI_NUM0+n);
    }
    fc_ci_key(image,&cursor,&key,"NumPad -",FC_CI_SUB);
    fc_ci_key(image,&cursor,&key,"+",FC_CI_ADD);
    fc_ci_key(image,&cursor,&key,"*",FC_CI_MUL);
    fc_ci_key(image,&cursor,&key,"NumPad /",FC_CI_DIV);
    fc_ci_key(image,&cursor,&key,"Ctrl",FC_CI_CTRL);
    fc_ci_key(image,&cursor,&key,"LShift",FC_CI_LSHIFT);
    fc_ci_key(image,&cursor,&key,"RShift",FC_CI_RSHIFT);
    fc_ci_key(image,&cursor,&key,"LCtrl",FC_CI_LCTRL);
    fc_ci_key(image,&cursor,&key,"RCtrl",FC_CI_RCTRL);
    for (unsigned n=5;n<=8;n++) {
        snprintf(name,sizeof name,"F%u",n);
        fc_ci_key(image,&cursor,&key,name,FC_CI_F1+n-1);
    }
    /* First match wins when writing. Accept a literal space on read. */
    fc_ci_key(image,&cursor,&key,"Space",FC_CI_SPACE);
    fc_ci_key(image,&cursor,&key," ",FC_CI_SPACE);
    fc_ci_key(image,&cursor,&key,"End",FC_CI_END);
    fc_ci_key(image,&cursor,&key,"Home",FC_CI_HOME);
    fc_ci_key(image,&cursor,&key,"Insert",FC_CI_INSERT);
    fc_ci_key(image,&cursor,&key,"Delete",FC_CI_DELETE);
    fc_ci_key(image,&cursor,&key,"Help",FC_CI_HELP);
    fc_ci_key(image,&cursor,&key,"Tab",FC_CI_TAB);
    fc_ci_key(image,&cursor,&key,"Alt",FC_CI_ALT);
    fc_ci_key(image,&cursor,&key,"Backspace",FC_CI_BACK);
    fc_ci_key(image,&cursor,&key,"Page Up",FC_CI_PAGE_UP);
    fc_ci_key(image,&cursor,&key,"Page Down",FC_CI_PAGE_DOWN);
    fc_ci_key(image,&cursor,&key,"NumPad .",FC_CI_DOT);
    fc_ci_key(image,&cursor,&key,"Menu",FC_CI_MENU);

    /* Preserve the original bracket pairing even on a US keyboard. */
    fc_ci_key(image,&cursor,&key,"=",0xbb);
    fc_ci_key(image,&cursor,&key,",",0xbc);
    fc_ci_key(image,&cursor,&key,"-",0xbd);
    fc_ci_key(image,&cursor,&key,".",0xbe);
    fc_ci_key(image,&cursor,&key,"]",0xdb);
    fc_ci_key(image,&cursor,&key,"[",0xdd);
    fc_ci_key(image,&cursor,&key,"'",0xde);
    fc_ci_pair(image,key,FC_CI_SEPARATOR,0xdc); /* shared with the directory reader */
    key+=8;
    fc_ci_key(image,&cursor,&key,"/",0xbf);
    fc_ci_key(image,&cursor,&key,";",0xba);
    fc_ci_key(image,&cursor,&key,"`",0xc0);

    fc_ci_word(image,FC_CI_DEVICE_NAMES,FC_CI_KEYBOARD_NAME);
    fc_ci_word(image,FC_CI_DEVICE_NAMES+4,fc_ci_token(image,&cursor,"Joystick"));
    fc_ci_word(image,FC_CI_DEVICE_NAMES+8,fc_ci_token(image,&cursor,"Mouse"));
    unsigned pad=FC_CI_PAD_NAMES+4*8;
    for (unsigned button=0;button<=16;button++) {
        snprintf(name,sizeof name,"Button%u",button);
        fc_ci_key(image,&cursor,&pad,name,button);
    }
    fc_ci_pair(image,FC_CI_UNKNOWN,FC_CI_UNKNOWN_NAME,'0');
}

/* RGB555 guest inks. The stream initializer converts only entries 0..15
   on a 565 surface. The four remaining colors stay in their initial form. */
static inline void fc_ci_ink(unsigned char *image, unsigned index,
                             unsigned red, unsigned green, unsigned blue) {
    uint16_t color=(uint16_t)((red<<10)|(green<<5)|blue);
    memcpy(fc_ci_at(image,0x48b2b0+2*index),&color,sizeof color);
}
static inline void fc_ci_palette(unsigned char *image) {
    /* Black starts at zero. Three tinted primaries above a dark floor,
       three pure primaries and the complementary pairs surround gray
       and white. Complementary order is yellow, magenta, cyan. */
    for (unsigned channel=0;channel<3;channel++) {
        fc_ci_ink(image,1+channel,channel==0?31:10,channel==1?31:10,channel==2?31:10);
        fc_ci_ink(image,5+channel,channel==0?31:0,channel==1?31:0,channel==2?31:0);
        fc_ci_ink(image,9+channel,channel==2?0:31,channel==1?0:31,channel==0?0:31);
    }
    fc_ci_ink(image,4,16,16,16);
    fc_ci_ink(image,8,31,31,31);
    fc_ci_ink(image,12,24,16,0);   /* amber */
    fc_ci_ink(image,13,20,0,20);   /* violet */
    fc_ci_ink(image,14,0,20,20);   /* teal */
    fc_ci_ink(image,15,19,25,25);  /* light gray-blue */
    fc_ci_ink(image,16,11,23,31);  /* sky blue */
    for (unsigned i=17;i<20;i++) fc_ci_ink(image,i,31,31,31);
}

/* The ring renderer reflects a sampled strip into eight octants. For
   positive Z, pair the two X signs before swapping axes. For negative Z,
   pair the two axis orders before changing X from negative to positive. */
static inline void fc_ci_octants(unsigned char *image) {
    enum { negate_x=1, negate_z=2, swap_axes=4 };
    for (unsigned pair=0;pair<2;pair++) {
        for (unsigned side=0;side<2;side++) {
            unsigned offset=4*(2*pair+side);
            unsigned north=(pair?swap_axes:0)|(side?negate_x:0);
            unsigned south=negate_z|(pair?0:negate_x)|(side?swap_axes:0);
            fc_ci_word(image,0x48b780+offset,north);
            fc_ci_word(image,0x48b790+offset,south);
        }
    }
}

static inline void fc_init_controls(unsigned char *image) {
    fc_ci_services(image);
    fc_ci_presets(image);
    fc_ci_names(image);
    fc_ci_palette(image);
    fc_ci_octants(image);
}

#endif
