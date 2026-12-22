#ifndef FC_NATIVE_INITIAL_MENUS_H
#define FC_NATIVE_INITIAL_MENUS_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "ui/rewrite_menu_layout.h"

/* Use the fixed text slots filled by fc_init_language and the callback
   identifiers from the player registry. Guest addresses are offsets in
   the simulated image. Unused fields, indices and alignment gaps start
   at zero. Several records may refer to the same caption. */
static inline unsigned char *fc_mn_at(unsigned char *image, unsigned address) {
    return image + (address - 0x400000u);
}
static inline void fc_mn_word(unsigned char *image, unsigned address, uint32_t value) {
    memcpy(fc_mn_at(image,address),&value,sizeof value);
}
static inline void fc_mn_count(unsigned char *image, unsigned address, uint16_t count) {
    memcpy(fc_mn_at(image,address),&count,sizeof count);
}
static inline void fc_mn_text(unsigned char *image, unsigned address, const char *text) {
    memcpy(fc_mn_at(image,address),text,strlen(text)+1);
}

/* The dialog shim uses pairs of a Win32 child ID and a caption address.
   IDs are local to the dialog. For example, 1112 is a brightness control
   in preferences, but accepts a save in the slot dialog. */
static inline void fc_mn_bind(unsigned char *image, unsigned *row, unsigned child,
                              unsigned caption) {
    fc_mn_word(image,*row,child);
    fc_mn_word(image,*row+4,caption);
    *row+=8;
}
static inline void fc_mn_accept(unsigned char *image, unsigned *row, unsigned ok) {
    fc_mn_bind(image,row,ok,0x48666c);
    fc_mn_bind(image,row,ok+1,0x486664);
}
static inline void fc_mn_dialogs(unsigned char *image) {
    enum {
        volume_sfx=0x486698, off=0x486694, maximum=0x486690,
        volume_music=0x486680, volume_movies=0x486670,
        first_player=0x486658, second_player=0x48664c, profile=0x486634,
        forward=0x486624, reverse=0x486614, left=0x486608, right=0x4865fc,
        gun=0x4865f0, heavy=0x4865e0, special=0x4865d0, jump=0x4865c8,
        action=0x4865bc, target=0x4865ac, jink_right=0x4865a0, jink_left=0x486594,
        map=0x48658c, camera=0x486580,
        keyboard=0x486574, sidewinder=0x486560, gravis=0x486550,
        display=0x486540, window_only=0x486520, fullscreen=0x486514, coloring=0x486500,
        processor=0x4864ec, configure=0x4864d0, audio=0x4864c8, glide=0x4864b8,
        filtering=0x4864ac, gamma_label=0x486498, minimum=0x486494,
        resume=0x486488, abort_game=0x48647c, controller=0x486470,
        connection=0x486460, game_name=0x486454, player_name=0x486448,
        status=0x486434, host=0x48642c, split=0x486418, available=0x486400,
        join=0x4863f8, cancel=0x486664
    };

    unsigned row=0x486040;
    fc_mn_bind(image,&row,1120,volume_sfx);
    fc_mn_bind(image,&row,1150,off);
    fc_mn_bind(image,&row,1153,maximum);
    fc_mn_bind(image,&row,1121,volume_music);
    fc_mn_bind(image,&row,1123,volume_movies);
    fc_mn_accept(image,&row,1104);

    row=0x486078;
    fc_mn_bind(image,&row,1025,first_player);
    fc_mn_bind(image,&row,1154,second_player);
    for (unsigned player=0;player<2;player++) fc_mn_bind(image,&row,1135+player,profile);
    fc_mn_bind(image,&row,1024,forward);
    fc_mn_bind(image,&row,1036,reverse);
    fc_mn_bind(image,&row,1039,left);
    fc_mn_bind(image,&row,1045,right);
    fc_mn_bind(image,&row,1048,gun);
    fc_mn_bind(image,&row,1051,heavy);
    fc_mn_bind(image,&row,1054,special);
    fc_mn_bind(image,&row,1046,jump);
    fc_mn_bind(image,&row,1050,action);
    fc_mn_bind(image,&row,1029,target);
    fc_mn_bind(image,&row,1057,jink_right);
    fc_mn_bind(image,&row,1060,jink_left);
    fc_mn_bind(image,&row,1062,map);
    fc_mn_bind(image,&row,1063,camera);
    fc_mn_accept(image,&row,1027);

    row=0x486118;
    fc_mn_bind(image,&row,1130,keyboard);
    fc_mn_bind(image,&row,1131,sidewinder);
    fc_mn_bind(image,&row,1132,gravis);
    fc_mn_accept(image,&row,1133);

    row=0x486140;
    fc_mn_bind(image,&row,1155,display);
    fc_mn_bind(image,&row,1110,window_only);
    fc_mn_bind(image,&row,1012,fullscreen);
    fc_mn_bind(image,&row,1014,coloring);
    fc_mn_bind(image,&row,1111,processor);
    fc_mn_bind(image,&row,1099,configure);
    fc_mn_bind(image,&row,1100,audio);
    fc_mn_accept(image,&row,1001);
    fc_mn_bind(image,&row,1125,glide);
    fc_mn_bind(image,&row,1013,filtering);
    fc_mn_bind(image,&row,1112,gamma_label);
    fc_mn_bind(image,&row,1127,minimum);
    fc_mn_bind(image,&row,1128,maximum);

    row=0x4861b0;
    fc_mn_bind(image,&row,1138,resume);
    fc_mn_bind(image,&row,1137,abort_game);
    fc_mn_bind(image,&row,1139,audio);
    fc_mn_bind(image,&row,1140,controller);
    row=0x4861d0;
    fc_mn_accept(image,&row,1112);

    for (unsigned client=0;client<2;client++) {
        row=client?0x486218:0x4861e0;
        fc_mn_bind(image,&row,1156+client,connection);
        fc_mn_bind(image,&row,1151-client,client?available:game_name);
        fc_mn_bind(image,&row,1152,player_name);
        fc_mn_bind(image,&row,1143+client,status);
        unsigned begin=client?1139:1146;
        fc_mn_bind(image,&row,begin,client?join:host);
        fc_mn_bind(image,&row,begin+1,cancel);
        if (!client) fc_mn_bind(image,&row,1158,split);
    }
}

/* The settings UI shows the same 4:3 modes as display enumeration. Store
   the labels backwards on four-byte boundaries, one terminator per label.
   Bytes 12..19 of each mode are filled by the runtime probe. */
static inline unsigned fc_mn_prepend(unsigned char *image, unsigned *limit,
                                     const char *name) {
    *limit-=((unsigned)strlen(name)+4u)&~3u;
    fc_mn_text(image,*limit,name);
    return *limit;
}
static inline void fc_mn_display(unsigned char *image) {
    enum { software=0x4863ec, glide=0x4863e4, d3d=0x4863e0,
           automatic=0x4863d4, pentium=0x4863cc, pentium_ii=0x4863c0 };
    *fc_mn_at(image,0x486248)=1; /* stay in the application until Quit */
    fc_mn_word(image,0x48624c,1); /* preserved adjacent default, no known reader */
    for (unsigned index=0;index<3;index++) {
        unsigned renderer=0x486250+12*index, cpu=0x486278+8*index;
        fc_mn_word(image,renderer,index==0?software:index==1?glide:d3d);
        fc_mn_word(image,renderer+4,index);
        /* Separate byte flags, in Glide then D3D order. */
        if (index) *fc_mn_at(image,renderer+8+index-1)=1;
        fc_mn_word(image,cpu,index==0?automatic:index==1?pentium:pentium_ii);
        fc_mn_word(image,cpu+4,index);
    }
    fc_mn_word(image,0x486274,3);
    fc_mn_word(image,0x486290,UINT32_MAX); /* no input profile selected */

    static const unsigned widths[]={320,400,480,512,640,800,960,1024,1120,1280,1600};
    unsigned caption=0x48676c;
    for (unsigned i=0;i<sizeof widths/sizeof *widths;i++) {
        unsigned slot=0x487080+20*i, w=widths[i], h=w*3/4;
        fc_mn_word(image,slot,w);
        fc_mn_word(image,slot+4,h);
        fc_mn_word(image,slot+8,16);
        char label[24];
        snprintf(label,sizeof label,"%ux%u",w,h);
        fc_mn_prepend(image,&caption,label);
    }
}

/* Paths, key names and format contracts used by the configuration services.
   Software and the product key are also referenced as visible captions. */
static inline void fc_mn_config(unsigned char *image) {
    enum { cd=0x4875a4, product=0x486900, install=0x487598 };
    fc_mn_text(image,0x4863ec,"Software");
    fc_mn_text(image,product,"Future Cop");
    fc_mn_text(image,0x4875ac,"Electronic Arts");
    fc_mn_text(image,cd,"FCOP_CD");
    fc_mn_text(image,install,"Install Dir");
    fc_mn_word(image,0x487438,cd);
    fc_mn_word(image,0x48743c,product);
    fc_mn_word(image,0x487440,install);

    /* Each settings key occupies a multiple of eight bytes, at least 16. */
    static const char *const fields[]={
        "Settings","Resolution","FullScreen","Interlaced","ShowDebugText",
        "SoftwareRendering","FailRecovery","ProcessorType","PlayerName","ColoringIsOff",
        "SfxVolume","MusicVolume","MovieVolume"
    };
    unsigned key=0x487448;
    for (unsigned i=0;i<sizeof fields/sizeof *fields;i++) {
        fc_mn_text(image,key,fields[i]);
        unsigned bytes=((unsigned)strlen(fields[i])+8u)&~7u;
        key+=bytes<16?16:bytes;
    }

    /* Resource kinds 0 and 5 have no directory prefix. The following
       identifiers serve the registry backend and device lookups. */
    unsigned limit=install, roots=0x487520, backend=0x487538;
    fc_mn_word(image,roots+4,fc_mn_prepend(image,&limit,"Missions\\"));
    fc_mn_word(image,roots+8,fc_mn_prepend(image,&limit,"Movies\\"));
    fc_mn_word(image,roots+12,fc_mn_prepend(image,&limit,"FCopLAPD\\Missions\\"));
    fc_mn_word(image,roots+16,fc_mn_prepend(image,&limit,"Video\\"));
    fc_mn_word(image,backend,fc_mn_prepend(image,&limit,"Group"));
    fc_mn_word(image,backend+4,fc_mn_prepend(image,&limit,"Thrash Driver"));
    fc_mn_word(image,backend+8,fc_mn_prepend(image,&limit,"D3D Device"));
    fc_mn_text(image,0x4875c8,".\\");
    fc_mn_text(image,0x4875cc,"%s\\");
    fc_mn_text(image,0x4875d0,"%s\\%s");
    fc_mn_text(image,0x4875d8,"%s\\%s%s");

    fc_mn_text(image,0x486794,"rt");
    fc_mn_text(image,0x4867d4,"rb");
    fc_mn_text(image,0x4867d8,"%s\\save.cfg");
    fc_mn_text(image,0x4867e4,"wb");

    fc_mn_text(image,0x4866f4,"  %s"); /* peer name */
    fc_mn_text(image,0x4866fc,"* %s");
    fc_mn_text(image,0x486b30,"0x%08X");
    fc_mn_text(image,0x487420,"%02d");
    fc_mn_text(image,0x487428,"%ld");
    fc_mn_text(image,0x48742c,"%02ld:%02ld");

    fc_mn_text(image,0x488c08,"cwrules.mpg");
    fc_mn_text(image,0x488c50,"LdLax2.bmp");
    fc_mn_text(image,0x488c5c,"Lax2");
    fc_mn_text(image,0x488c80,"febmp.bin");
}

/* The results service walks a column one byte per row. Values below the
   spacing commands select captions. A statistic starts at 64 and carries
   the key accepted by playervalue. Paired columns share vertical spacing. */
static inline void fc_mn_results(unsigned char *image) {
    enum {
        winner, loser, final_level, created, destroyed, claimed, deaths, kills,
        tanks, jets, dreadnoughts, fortresses, turrets, outposts, walkers,
        points_left, points_scored, elapsed, first_death, first_capture, walking,
        hovering, play_again, next_level, quit_game,
        blank, short_gap, stop, statistic=64
    };
    /* The results captions occupy consecutive fixed slots in reverse
       opcode order. Use the capacity from the language layout, including
       padding. Changing the wording must never move a caption. */
    unsigned limit=0x4873f0;
    for (unsigned role=winner;role<blank;role++) {
        unsigned capacity;
        switch (role) {
        case winner: case loser: case final_level: case destroyed:
        case elapsed: case first_death:
            capacity=12; break;
        case dreadnoughts: case points_left: case points_scored:
        case first_capture: case walking:
            capacity=16; break;
        case fortresses: case outposts: case hovering:
            capacity=20; break;
        case play_again: capacity=64; break;
        case next_level: capacity=72; break;
        case quit_game: capacity=32; break;
        default: capacity=8; break;
        }
        limit-=capacity;
        fc_mn_word(image,0x487160+4*role,limit);
    }
    fc_mn_word(image,0x4871c4,0x487160);

    unsigned char *center=fc_mn_at(image,0x4871c8);
    unsigned char *summary=fc_mn_at(image,0x487210);
    *center++=*summary++=blank;
    for (unsigned unit=tanks;unit<=fortresses;unit++) {
        *center++=(unsigned char)unit;
        *summary++=blank;
    }
    *center++=*summary++=short_gap;
    *center++=*summary++=blank;
    *center++=turrets;
    *summary++=blank;
    /* The totals column shortens the first spacer after the turret
       row. The heading shortens the second. Both reach the same y. */
    *center++=blank;
    *summary++=short_gap;
    *center++=short_gap;
    *summary++=blank;
    *center++=walkers;
    *summary++=blank;
    *center++=*summary++=short_gap;
    *center++=outposts;
    *center++=points_left;
    *center++=points_scored;
    for (unsigned key=12;key<=14;key++) *summary++=(unsigned char)(statistic+key);
    *center++=*summary++=short_gap;
    *center++=elapsed;
    *summary++=statistic+19; /* sum of the two form timers */
    for (unsigned label=first_death;label<=hovering;label++) {
        *center++=(unsigned char)label;
        *summary++=(unsigned char)(statistic+15+label-first_death);
    }
    *center=*summary=stop;

    for (unsigned losses=0;losses<2;losses++) {
        unsigned char *heading=fc_mn_at(image,losses?0x4871f0:0x4871e0);
        unsigned char *column=fc_mn_at(image,losses?0x487200:0x487228);
        *heading++=losses?destroyed:created;
        *column++=blank;
        for (unsigned unit=tanks;unit<=fortresses;unit++) {
            *heading++=blank;
            *column++=(unsigned char)(statistic+2*(unit-tanks)+losses);
        }
        *heading++=*column++=short_gap;
        *heading++=losses?destroyed:claimed;
        *heading++=blank;
        *column++=blank;
        *column++=(unsigned char)(statistic+8+losses);
        *heading++=*column++=short_gap;
        *heading++=losses?deaths:kills;
        *column++=blank;
        *column++=losses?statistic+10:statistic+11;
        *heading=*column=stop;
    }
}

enum {
    FC_MN_FACE_SLOT=16,
    FC_MN_MAIN=0x4879b8, FC_MN_CONNECTED=0x487ac8,
    FC_MN_LEFT=0x488148, FC_MN_RIGHT=0x488170, FC_MN_EMPTY=0x488198,
    FC_MN_LEVEL=0x4888a0
};

/* A panel owns two independent lists. A button embeds the same row
   structure as a non-interactive picture, starting eight bytes in.
   Count and current selection are separate 16-bit fields. */
static inline void fc_mn_row(unsigned char *image, unsigned row, unsigned x, unsigned y,
                             unsigned pictures, unsigned count, unsigned flags) {
    fc_mn_word(image,row,x);
    fc_mn_word(image,row+4,y);
    fc_mn_word(image,row+8,pictures);
    fc_mn_count(image,row+PC_MENU_CHOICE_COUNT,(uint16_t)count);
    fc_mn_word(image,row+PC_MENU_ROW_FLAGS,flags);
}
static inline unsigned fc_mn_button(unsigned char *image, unsigned list, unsigned id,
                                    unsigned x, unsigned y, unsigned faces,
                                    uint32_t callback) {
    unsigned record=list+PC_MENU_BUTTON_BYTES*id;
    fc_mn_word(image,record,id);
    fc_mn_row(image,record+PC_MENU_BUTTON_ROW,x,y,faces,1,0);
    fc_mn_word(image,record+32,callback);
    return record;
}
static inline void fc_mn_panel(unsigned char *image, unsigned panel, unsigned x, unsigned y,
                               unsigned background, unsigned buttons, unsigned nbuttons,
                               unsigned rows, unsigned nrows, unsigned backings,
                               uint32_t callback) {
    fc_mn_word(image,panel,x);
    fc_mn_word(image,panel+4,y);
    fc_mn_word(image,panel+8,background);
    fc_mn_word(image,panel+12,buttons);
    fc_mn_word(image,panel+16,nbuttons);
    fc_mn_word(image,panel+20,rows);
    fc_mn_word(image,panel+24,nrows);
    fc_mn_word(image,panel+28,backings);
    fc_mn_word(image,panel+32,callback);
}

/* Graphic IDs refer to the installed front-end atlas. The third, hover,
   graphic defaults to zero, which allows fallback to the normal face. */
static inline void fc_mn_faces(unsigned char *image, unsigned faces, unsigned normal,
                               unsigned held) {
    fc_mn_word(image,faces,normal);
    fc_mn_word(image,faces+4,held);
}
static inline void fc_mn_arrow(unsigned char *image, unsigned faces, unsigned normal) {
    fc_mn_faces(image,faces,normal,normal+1);
}

/* menuchime reads the low halfword of a four-byte event slot.
   Resource IDs identify PCM samples in the menu sound bank. */
static inline void fc_mn_chime(unsigned char *image, unsigned event, uint16_t sample) {
    fc_mn_count(image,0x4875e8+4*event,sample);
}
static inline void fc_mn_chimes(unsigned char *image) {
    enum {
        pressed, start, level, rejected, option, weapon, mode, players, unchanged
    };
    enum { click=154 };
    fc_mn_chime(image,pressed,click);
    fc_mn_chime(image,start,157);
    fc_mn_chime(image,level,161);
    fc_mn_chime(image,rejected,155);
    fc_mn_chime(image,option,156);
    fc_mn_chime(image,weapon,162);
    fc_mn_chime(image,mode,159);
    fc_mn_chime(image,players,click);
    fc_mn_chime(image,unchanged,160);
}

static inline void fc_mn_home(unsigned char *image) {
    enum {
        new_game, load, save, host, join, preferences, help, quit,
        players, mode, briefing, start, leave
    };
    /* The connected page reuses the ordinary button faces, except Leave.
       Keep the linked controls at their original coordinates. */
    static const struct { unsigned x,y,graphic; uint32_t callback; } actions[]={
        [new_game]={68,32,82,FC_ENTRY_menunew},
        [load]={68,62,63,FC_ENTRY_menuload},
        [save]={68,92,135,FC_ENTRY_menusave},
        [host]={68,147,43,FC_ENTRY_menuhost},
        [join]={68,177,50,FC_ENTRY_menujoin},
        [preferences]={68,229,92,FC_ENTRY_menusettings},
        [help]={68,259,35,FC_ENTRY_menuhelp},
        [quit]={68,289,98,FC_ENTRY_menuquit},
        [players]={465,62,76,FC_ENTRY_menuplayers},
        [mode]={465,32,69,FC_ENTRY_menumode},
        [briefing]={275,291,7,FC_ENTRY_menumovie},
        [start]={420,291,130,FC_ENTRY_menustart},
        [leave]={68,147,174,FC_ENTRY_menuleave}
    };
    static const unsigned linked[]={leave,preferences,mode,start};
    const unsigned mode_art=0x4876b0, player_art=0x4876b8;
    *fc_mn_at(image,0x4875e0)=1; /* preserved adjacent default, no known reader */
    *fc_mn_at(image,0x4875e4)=1; /* mode button initially enabled */
    fc_mn_word(image,0x4876a8,66); /* shared animation countdown in ms */
    fc_mn_word(image,mode_art,86);
    fc_mn_word(image,mode_art+4,16);
    for (unsigned i=0;i<2;i++) fc_mn_word(image,player_art+4*i,i+1);

    for (unsigned network=0;network<2;network++) {
        unsigned panel=network?FC_MN_CONNECTED:FC_MN_MAIN;
        unsigned buttons=network?0x487a18:PC_MENU_MAIN_BUTTONS;
        unsigned rows=network?0x4879e0:0x4876c0;
        unsigned count=network?(unsigned)(sizeof linked/sizeof *linked):leave;
        fc_mn_row(image,rows,290,32,mode_art,2,0);
        fc_mn_row(image,rows+PC_MENU_ROW_BYTES,290,62,player_art,2,0);
        for (unsigned i=0;i<count;i++) {
            unsigned action=network?linked[i]:i;
            unsigned faces=action==leave?0x487a08:0x4876e8+FC_MN_FACE_SLOT*action;
            if (!network || action==leave) {
                unsigned normal=actions[action].graphic;
                fc_mn_faces(image,faces,normal,normal+(action==start?2:1));
            }
            fc_mn_button(image,buttons,i,actions[action].x,actions[action].y,
                         faces,actions[action].callback);
        }
        fc_mn_panel(image,panel,0,0,65,buttons,count,rows,2,0,
                    network?FC_ENTRY_menunames:0);
    }
}

enum {
    FC_MN_CARDS=0x487af0, FC_MN_ICONS=0x487b80, FC_MN_DIFFICULTY=0x487bc8,
    FC_MN_AMMO=0x487bd8, FC_MN_STATUS=0x487c38,
    FC_MN_ARROWS=0x487e08
};

/* The caption catalog follows numeric weapon IDs. Two of the selectors
   swap the second and third entries. Progression and pictures both follow
   selector order. The two players share icons but have separate card lists. */
static inline void fc_mn_weapons(unsigned char *image) {
    enum {
        minigun, laser, flamer, electric, shield,
        hellfire, beam, rocket, torpedo, drone,
        mortar, plasma, mines, shockwave, grenade
    };
    static const struct { unsigned caption,icon,card,first_stage; } weapon[]={
        [minigun]  ={0x4863b4, 74, 75,0},
        [laser]    ={0x4863ac, 56, 57,4},
        [flamer]   ={0x48639c, 22, 23,1},
        [electric] ={0x48638c, 20, 21,7},
        [shield]   ={0x486380,123,101,0},
        [hellfire] ={0x486378, 37, 40,0},
        [beam]     ={0x48636c, 13, 14,1},
        [rocket]   ={0x486360, 39, 45,3},
        [torpedo]  ={0x486350, 24, 25,6},
        [drone]    ={0x486344, 52, 53,0},
        [mortar]   ={0x48633c, 78, 79,0},
        [plasma]   ={0x48632c, 88, 89,3},
        [mines]    ={0x486324,143, 73,2},
        [shockwave]={0x486318,137,124,5},
        [grenade]  ={0x486310, 28, 29,0}
    };
    for (unsigned i=0;i<sizeof weapon/sizeof *weapon;i++) {
        unsigned bank=i/5, rank=i%5;
        unsigned choice=(bank!=1 && (rank==1 || rank==2))?3-rank:rank;
        unsigned gap=(bank==0 && rank==4) || (bank==1 && rank>0);
        unsigned id=16*bank+rank+gap; /* unused IDs 4 and 17 */
        fc_mn_word(image,0x486298+8*i,id);
        fc_mn_word(image,0x48629c+8*i,weapon[i].caption);

        unsigned slot=5*bank+choice;
        *fc_mn_at(image,0x487610+slot)=i!=torpedo && i!=plasma;
        for (unsigned stage=0;stage<=8;stage++)
            *fc_mn_at(image,0x487620+15*stage+slot)=stage>=weapon[i].first_stage;

        unsigned offset=24*bank+4*choice;
        fc_mn_word(image,FC_MN_ICONS+offset,weapon[i].icon);
        for (unsigned player=0;player<2;player++)
            fc_mn_word(image,FC_MN_CARDS+72*player+offset,weapon[i].card);
    }
}

/* Three eight-frame ammunition loops. The gun uses two older pictures
   before its contiguous frames. The special strip swaps the endpoints. */
static inline void fc_mn_preview(unsigned char *image) {
    for (unsigned frame=0;frame<8;frame++) {
        unsigned gun=frame==0?87:frame==1?129:158+frame;
        unsigned special=frame==0?7:frame==7?0:frame;
        fc_mn_word(image,FC_MN_AMMO+4*frame,gun);
        fc_mn_word(image,FC_MN_AMMO+32+4*frame,166+frame);
        fc_mn_word(image,FC_MN_AMMO+64+4*frame,152+special);
    }
    fc_mn_word(image,FC_MN_DIFFICULTY,17);   /* hard */
    fc_mn_word(image,FC_MN_DIFFICULTY+4,84); /* normal */
    fc_mn_word(image,FC_MN_DIFFICULTY+8,19); /* easy */
    for (unsigned i=0;i<3;i++) fc_mn_word(image,FC_MN_STATUS+4*i,144+i);
}

static inline void fc_mn_loadout(unsigned char *image, unsigned player) {
    enum { animated=2 };
    unsigned rows=pc_menu_weapon_icon(player,0);
    unsigned buttons=PC_MENU_GEAR_P1+PC_MENU_GEAR_PER_PLAYER*PC_MENU_BUTTON_BYTES*player;
    unsigned dx=326*player;
    for (unsigned bank=0;bank<3;bank++) {
        unsigned y=333+49*bank, icon=rows+PC_MENU_ROW_BYTES*bank;
        fc_mn_row(image,icon,dx+104,y,FC_MN_ICONS+24*bank,5,0);
        fc_mn_row(image,icon+PC_MENU_CARD_OFFSET,dx+176,y-2,FC_MN_CARDS+72*player+24*bank,5,0);
        fc_mn_row(image,icon+7*PC_MENU_ROW_BYTES,dx+154,y+11,FC_MN_AMMO+32*bank,8,animated);

        /* The reset path redraws from one pixel above the resting icon. */
        unsigned slot=pc_menu_weapon_slot(player,bank);
        fc_mn_word(image,0x488958+4*slot,dx+104);
        fc_mn_word(image,0x488970+4*slot,y-1);
        fc_mn_word(image,pc_menu_weapon_icon_pointer(slot),icon);
        for (unsigned down=0;down<2;down++) {
            unsigned id=bank+3*down;
            unsigned faces=FC_MN_ARROWS+FC_MN_FACE_SLOT*id;
            unsigned lower=bank==0?30:bank==1?46:125;
            if (!player) fc_mn_arrow(image,faces,lower+(down?0:2));
            fc_mn_button(image,buttons,id,dx+153,y+31*down,faces,
                         player?FC_ENTRY_weapontwo:FC_ENTRY_weaponone);
        }
    }
    fc_mn_row(image,rows+6*PC_MENU_ROW_BYTES,dx+18,453,FC_MN_DIFFICULTY,3,0);
    fc_mn_row(image,rows+10*PC_MENU_ROW_BYTES,dx+6,330,FC_MN_STATUS,3,animated);
    for (unsigned left=0;left<2;left++) {
        unsigned faces=FC_MN_ARROWS+(7-left)*FC_MN_FACE_SLOT;
        if (!player) fc_mn_arrow(image,faces,left?3:5);
        fc_mn_button(image,buttons,PC_MENU_WEAPON_ARROWS+left,dx+(left?3:83),453,faces,
                     player?FC_ENTRY_cycle_p2_difficulty:FC_ENTRY_cycle_p1_difficulty);
    }
    fc_mn_panel(image,player?FC_MN_RIGHT:FC_MN_LEFT,320*player,324,66+player,
                buttons,PC_MENU_GEAR_PER_PLAYER,rows,11,0,
                player?FC_ENTRY_rightcaption:FC_ENTRY_leftcaption);
}

/* A mission owns its archive and media names. Its title and its map
   marker are addressed separately. Title order on the atlas differs from
   campaign order. The two final Assault markers also swap storage slots. */
static inline void fc_mn_maps(unsigned char *image) {
    enum {
        proving, jungle, keys, assault_venice, cantina, bug_hunt,
        griffith, zuma, tar_pits, venice, prison, studio, spaceport, long_beach
    };
    static const struct {
        const char *archive, *preview, *loading;
        unsigned title_slot, title, marker, x, y;
    } maps[]={
        [proving]       ={"Slim", "slim",  "Slim",0, 91, 90,321,145},
        [jungle]        ={"ConFt","jungle","ConF",1,138,139,490,171},
        [keys]          ={"hk",   "hk",    "Hk",  2, 41, 42,419,136},
        [assault_venice]={"Ovmp", "ovmp",  "OVMP",3,140,142,443,230},
        [cantina]       ={"Mp",   "mp",    NULL,  4, 11, 12,484, 97},
        [bug_hunt]      ={"Joke", "joke",  "Jk",  5,  9, 10,342,165},
        [griffith]      ={"M2c",  "griff", "Grf", 1, 26, 27,442, 97},
        [zuma]          ={"M3a",  "zuma",  "Cuc", 0,150,151,376,103},
        [tar_pits]      ={"M3b",  "walka", "Maw", 4, 55, 61,425,182},
        [venice]        ={"Ov",   "venice","OV",  6,140,142,443,230},
        [prison]        ={"M1a1", "hell",  "Hg",  2, 38, 34,457,148},
        [studio]        ={"Un",   "studio","UN",  3,133,134,472,198},
        [spaceport]     ={"Lax1", "space", "LAX1",5, 58, 59,395,208},
        [long_beach]    ={"M4a1", "lbeach","Lb",  7, 60, 62,489,230}
    };
    unsigned files=0x488bd0, briefing=0;
    unsigned sidebar=0x4881f8, movie_faces=0x488488;
    fc_mn_word(image,sidebar,18);
    fc_mn_faces(image,movie_faces,80,81);
    for (unsigned crime=0;crime<2;crime++) {
        unsigned panel=crime?PC_MENU_CW_PANEL:PC_MENU_PA_PANEL;
        unsigned buttons=crime?PC_MENU_CW_BUTTONS:PC_MENU_PA_BUTTONS;
        unsigned rows=crime?PC_MENU_CW_TITLE:PC_MENU_PA_TITLE;
        unsigned backing=0x4883a0+4*crime, background=crime?71:72;
        unsigned first=crime?griffith:proving;
        unsigned count=crime?long_beach-griffith+1:bug_hunt-proving+1;
        unsigned titles=0x4881c0+4*first;
        fc_mn_word(image,backing,background);
        fc_mn_row(image,rows,305,269,titles,count,0);
        fc_mn_row(image,pc_menu_sidebar(crime),305,256,sidebar,1,0);
        for (unsigned i=0;i<count;i++) {
            unsigned map=first+i, row=0x488250+24*map;
            unsigned title=maps[map].title_slot;
            unsigned marker_slot=(map==cantina || map==bug_hunt)?(title^1u):title;
            unsigned faces=0x4883a8+FC_MN_FACE_SLOT*(first+marker_slot);
            fc_mn_word(image,titles+4*title,maps[map].title);
            fc_mn_faces(image,faces,0,maps[map].marker);
            unsigned button=fc_mn_button(image,buttons,i,maps[map].x,maps[map].y,
                                         faces,FC_ENTRY_menumap);
            fc_mn_word(image,button+4,4); /* map markers do not track hover */
            fc_mn_word(image,button+PC_MENU_BUTTON_FLAGS,map==griffith || map==jungle);
            *fc_mn_at(image,button+28)=1; /* redraw panel backing */

            char name[32];
            fc_mn_word(image,row,i);
            fc_mn_word(image,row+4,fc_mn_prepend(image,&files,maps[map].archive));
            if (crime) {
                snprintf(name,sizeof name,"brief%u.mpg",i+1);
                briefing=fc_mn_prepend(image,&files,name);
            } else if (map==proving) {
                briefing=fc_mn_prepend(image,&files,"multibrf.mpg");
            }
            fc_mn_word(image,row+8,briefing);
            snprintf(name,sizeof name,"po_%s.mpg",maps[map].preview);
            fc_mn_word(image,row+12,fc_mn_prepend(image,&files,name));
            if (maps[map].loading) snprintf(name,sizeof name,"Ld%s.bmp",maps[map].loading);
            else memcpy(name,"Load.bmp",sizeof "Load.bmp");
            fc_mn_word(image,row+16,fc_mn_prepend(image,&files,name));
            fc_mn_count(image,row+20,(uint16_t)title);
        }
        unsigned movie=fc_mn_button(image,buttons,count,300,98,movie_faces,FC_ENTRY_menubrief);
        fc_mn_count(image,movie+20,2);
        fc_mn_panel(image,panel,296,95,background,buttons,count+1,rows,2,backing,0);
    }
}

static inline void fc_mn_levels(unsigned char *image) {
    enum { levels=FC_ASSAULT_LEVELS, pictures=0x4887b0, rows=0x488800, arrows=0x488828,
           buttons=PC_MENU_LEVEL_BUTTONS };
    for (unsigned side=0;side<2;side++) {
        unsigned list=pictures+4*levels*side;
        /* On both strips the atlas stores level 10 between 1 and 2. */
        for (unsigned level=1;level<=levels;level++) {
            unsigned index=level==1?0:level==levels?1:level;
            fc_mn_word(image,list+4*(level-1),103+levels*side+index);
        }
        fc_mn_row(image,rows+PC_MENU_ROW_BYTES*side,side?335:394,side?348:453,list,levels,0);
        unsigned faces=arrows+FC_MN_FACE_SLOT*side;
        fc_mn_arrow(image,faces,side?3:5);
        unsigned button=fc_mn_button(image,buttons,side,side?329:416,453,faces,FC_ENTRY_menulevel);
        *fc_mn_at(image,button+28)=1;
    }
    fc_mn_panel(image,FC_MN_LEVEL,320,324,68,buttons,2,rows,2,0,0);
}

static inline void fc_mn_pages(unsigned char *image) {
    fc_mn_panel(image,FC_MN_EMPTY,320,324,15,0,0,0,0,0,0);
    /* Each local mode has solo and two-player pages. Network pages both
       show two loadouts and have their mode order reversed. */
    for (unsigned page=0;page<6;page++) {
        unsigned layout=PC_MENU_CW_SOLO+PC_MENU_PAGE_BYTES*page;
        unsigned network=page>=4, crime=network?page==5:page<2;
        unsigned two=network || (page&1);
        unsigned right=two?FC_MN_RIGHT:crime?FC_MN_EMPTY:FC_MN_LEVEL;
        fc_mn_word(image,layout,network?FC_MN_CONNECTED:FC_MN_MAIN);
        fc_mn_word(image,layout+4,FC_MN_LEFT);
        fc_mn_word(image,layout+8,right);
        fc_mn_word(image,layout+PC_MENU_MAP_PANEL,crime?PC_MENU_CW_PANEL:PC_MENU_PA_PANEL);
    }
    fc_mn_word(image,0x488954,10); /* preserved layout tail, no known reader */
}

static inline void fc_init_menus(unsigned char *image) {
    fc_mn_dialogs(image);
    fc_mn_display(image);
    fc_mn_config(image);
    fc_mn_results(image);
    fc_mn_chimes(image);
    fc_mn_home(image);
    fc_mn_weapons(image);
    fc_mn_preview(image);
    for (unsigned player=0;player<2;player++) fc_mn_loadout(image,player);
    fc_mn_maps(image);
    fc_mn_levels(image);
    fc_mn_pages(image);
}

#endif
