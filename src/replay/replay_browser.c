/* The library belongs to the main menu. Recording state, game progress
   and the selected mission stay in that window for the entire visit. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "replay_session.h"
#include "replay_bookmarks.h"
#include "replay_viewer.h"
#include "ui/panel.h"
#include "ui/mainmenu.h"
#include "ui/frontend.h"
#include "maps/custom.h"
#include "platform/window_mode.h"
#ifdef _WIN32
#include "replay_retention.h"
#endif
#include "gameplay/missions/mission_slots.h"

enum { PAGE=FC_REPLAYS_PER_PAGE };

static int choose(fc_panel panel){
    int action;
    do action=fc_panel_show(&panel);while(action>=FC_REVERSE);
    return action;
}
static int choose_replay(fc_panel menu,const fc_replay_view *view){
    fc_panel_values values={.page=FC_SETTINGS_REPLAY,.replay=view};
    int action;
    do action=fc_panel_settings(&menu,&values,NULL,NULL);while(action>=FC_REVERSE);
    return action;
}
static void notice(const char *title,const char *body){
    choose((fc_panel){title,body,1,0,{"OK"},0});
}
static void stamp(char out[16],uint64_t clock){
    unsigned sec=(unsigned)(clock/300);
    snprintf(out,16,"%02u:%02u",sec/60,sec%60);
}
static int continuation(const fc_replay_entry *e){return fc_archive_requires_previous(e->archive);}
static const char *entry_name(const fc_replay_entry *e){
    if(e->status==FC_REPLAY_INCOMPLETE)return "UNFINISHED";
    if(e->status!=FC_REPLAY_READY)return "UNREADABLE";
    if(continuation(e))return "LAX SPACEPORT PART 2";
    if(!strcasecmp(e->archive,"Lax1"))return "LAX SPACEPORT PART 1";
    if(e->custom)return "CUSTOM MAP";
    return fc_district_label(e->mode,e->slot);
}
static void describe(char *out,size_t cap,const fc_replay_entry *e){
    const char *mode=e->custom?"CUSTOM":e->mode?"CRIME WAR":"PRECINCT ASSAULT";
    char level[24]="";
    if(e->level && !e->mode && e->players==1)snprintf(level,sizeof level,"   LEVEL %u",e->level);
    snprintf(out,cap,"%s   %u PLAYER%s%s%s",mode,e->players,e->players==1?"":"S",
             level,e->assisted?"   TOOLS":"");
}
static int save(const fc_replay_entry *e,const fc_watch_edits *edits,fc_replay_entry *saved){
    int result;
    while((result=fc_replay_save(e,edits->marks,edits->count,saved))==FC_SAVE_FAILED){
        if(choose((fc_panel){"CANNOT SAVE COPY",
                "CHECK FREE SPACE AND FOLDER ACCESS.\nTHE ORIGINAL FILE IS UNCHANGED.",
                2,0,{"RETRY","DISCARD NEW MARKS"},0})==0)continue;
        if(fc_window_close_requested() ||
           choose((fc_panel){"DISCARD NEW MARKS?",
                   "THE NEW NOTES AND BOOKMARKS WILL BE LOST.",
                   2,1,{"DISCARD","CANCEL"},0})==0)return 0;
    }
    fprintf(stderr,"replay copy saved marks=%u ticks=%u%s\n",edits->count,e->ticks,
            result==FC_SAVE_REFRESH?" awaiting refresh":"");
    char body[256];
    snprintf(body,sizeof body,"YOUR NOTES AND MARKS ARE IN THE NEW COPY\n"
             "IN OPENFCENGINE-REPLAYS.\nTHE ORIGINAL IS UNCHANGED.\n\n%s%s",
             continuation(e)?"PART 2 NEEDS PART 1 AND CANNOT PLAY ALONE.":
             "PLAYBACK NEEDS THE MATCHING MAP FILE.",
             result==FC_SAVE_REFRESH?"\nREOPEN REPLAYS IF THE COPY IS MISSING.":"");
    notice("REPLAY SAVED",body);
    return 1;
}
static int watch(const fc_replay_entry *e,const fc_replay_details *d,unsigned selected,
                 fc_replay_entry *saved){
    fc_watch_edits edits={0};
    int status=fc_watch_launch(e,d,selected,&edits);
    if(status==FC_WATCH_MISSING)
        notice("MAP NOT FOUND","THIS REPLAY NEEDS THE SAME MISSION FILE.\n"
            "CHECK MISSIONS OR MODS/CUSTOM_MISSIONS.");
    else if(status==FC_WATCH_INCOMPATIBLE)
        notice("CANNOT PLAY REPLAY","THE SAVED SETUP DOES NOT MATCH THIS MISSION.\n"
            "TRY A RECORDING FROM THE CURRENT PLAYER.");
    else if(status==FC_WATCH_NO_PICTURE)
        notice("END OF REPLAY","PLAYBACK ENDED BEFORE THE GAME DREW\n"
               "THE REQUESTED FRAME. TRY AN EARLIER TIME.");
    else if(status!=FC_WATCH_STOPPED && status!=FC_WATCH_ENDED)
        notice("PLAYBACK STOPPED","THE REPLAY COULD NOT BE PLAYED TO THE END.\n"
            "CHECK THE FILE AND THE GAME VERSION.");
    else if(edits.drift){
        char message[240];
        snprintf(message,sizeof message,
             "THE GAME STATE DIFFERED AT TICK %u.\n"
             "LATER EVENTS MAY LOOK DIFFERENT.\n\n"
             "THIS CAN HAPPEN WITH OLDER RECORDINGS\n"
             "OR MATCHES THAT CONTINUE A PREVIOUS ONE.",edits.drift);
        notice("REPLAY DIFFERENCE",message);
    }
    return edits.count && save(e,&edits,saved);
}

static int mark_view(const fc_replay_entry *e,const fc_replay_details *d,
                     const fc_replay_mark *mark,fc_replay_entry *saved){
    char label[16],body[80];
    stamp(label,mark->elapsed);
    const char *note=mark->text[0]?mark->text:"BOOKMARK";
    int linked=continuation(e),full=d->total>=FC_REPLAY_MARK_LIMIT;
    snprintf(body,sizeof body,"%s     TICK %u",label,mark->tick);
    fc_replay_view view={.screen=FC_BOOKMARK,.moment={.note=note,
        .warning=full?"BOOKMARK LIMIT REACHED.":NULL},
        .status=linked?"LAX PART 2 NEEDS PART 1 TO PLAY.":
                       "PLAY FROM THE START AND PAUSE AT THIS MARK."};
    for(;;){
        int choice=choose_replay((fc_panel){"BOOKMARK",body,3,0,
              {"PLAY TO MARK","ADD NOTE HERE","BACK"},(linked?1u:0)|(full?2u:0)},&view);
        if(choice==0 && !linked)return watch(e,d,(unsigned)(mark-d->marks)+1,saved);
        if(choice!=1)return 0;
        fc_watch_edits edits={.count=1};
        edits.marks[0].tick=mark->tick;
        if(fc_panel_note(edits.marks[0].text,sizeof edits.marks[0].text,NULL))
            return save(e,&edits,saved);
    }
}
static int bookmarks(const fc_replay_entry *e,const fc_replay_details *d,fc_replay_entry *saved){
    unsigned begin=0;
    while(d->count){
        unsigned n=d->count-begin;
        if(n>PAGE)n=PAGE;
        char labels[PAGE][16],ticks[PAGE][24],body[80];
        snprintf(body,sizeof body,"%u - %u OF %u     %s",begin+1,begin+n,d->total,entry_name(e));
        fc_replay_view view={.screen=FC_BOOKMARKS,.list={.count=(int)n,.previous=begin!=0},
            .status=d->total>d->count?"FIRST 128 BOOKMARKS SHOWN.":
                    continuation(e)?"LAX PART 2   VIEW OR ANNOTATE ONLY.":NULL};
        fc_panel_values values={.page=FC_SETTINGS_REPLAY,.replay=&view};
        fc_panel menu={"BOOKMARKS",body,0,0,{0},0};
        for(unsigned i=0;i<n;++i){
            const fc_replay_mark *m=&d->marks[begin+i];
            stamp(labels[i],m->elapsed);
            snprintf(ticks[i],sizeof ticks[i],"TICK %u",m->tick);
            view.list.item[i]=(fc_replay_caption){.description=ticks[i],.tag=m->text};
            menu.labels[menu.rows++]=labels[i];
        }
        int prev=-1,next=-1;
        if(begin){prev=menu.rows;menu.labels[menu.rows++]="PREVIOUS MARKS";}
        if(begin+n<d->count){next=menu.rows;menu.labels[menu.rows++]="NEXT MARKS";}
        menu.labels[menu.rows++]="BACK";
        for(;;){
            int choice=fc_panel_settings(&menu,&values,NULL,NULL);
            if(choice<0 || choice==menu.rows-1)return 0;
            if(choice>=FC_REVERSE){
                choice=choice<2*FC_REVERSE?prev:next;
                if(choice>=0)fc_panel_click();
            }
            if(choice<0)continue;
            if(choice==prev){begin-=PAGE;break;}
            if(choice==next){begin+=PAGE;break;}
            if((unsigned)choice<n && mark_view(e,d,d->marks+begin+choice,saved))return 1;
        }
    }
    return 0;
}

/* One panel line fits every game-generated filename. Imported names may
   contain characters outside the menu face or need middle truncation. */
static void file_label(char out[56],const fc_replay_entry *e){
    size_t n=wcslen(e->file);
    for(size_t i=0;i<n && i<55;i++){
        if(n>55 && i>=26 && i<29){out[i]='.';continue;}
        unsigned c=e->file[n>55 && i>=29?n-55+i:i];
        if(c>='a' && c<='z')c-='a'-'A';
        out[i]=fc_replay_note_char(c)?(char)c:'?';
    }
    out[n<55?n:55]=0;
}
static const char *file_kind(const fc_replay_entry *e){
    return e->legacy?"LEGACY RECORDING IN OPENFC-REPLAYS":
           e->saved?"SAVED COPY IN OPENFCENGINE-REPLAYS":
                    "ORIGINAL RECORDING IN OPENFCENGINE-REPLAYS";
}
static int confirm_delete(const fc_replay_entry *e){
    char file[56],body[80];
    file_label(file,e);
    snprintf(body,sizeof body,"%s     %llu BYTES",e->date,(unsigned long long)e->size);
    fc_replay_view view={.screen=FC_DELETE_RECORDING,
        .info={entry_name(e),!strcasecmp(e->archive,"Lax1")?"LAX PART 2 MAY NEED THIS RECORDING.":
               "ONLY THIS FILE WILL BE DELETED.",file,file_kind(e)}};
    return choose_replay((fc_panel){"DELETE REPLAY?",body,2,1,
           {"DELETE PERMANENTLY","CANCEL"},0},&view)==0 && !fc_window_close_requested();
}

enum { UNCHANGED, COPY_SAVED, DELETE_SELECTED, REFRESH_LIST };
static int opened_detail(const fc_replay_entry *e,fc_replay_details *d,fc_replay_entry *saved){
    char mode[64],duration[16],marks[36],body[80],custom[64]="",file[56];
    describe(mode,sizeof mode,e);
    file_label(file,e);
    stamp(duration,d->elapsed);
    snprintf(marks,sizeof marks,"BOOKMARKS     %u",d->total);
    snprintf(body,sizeof body,"%s     DURATION %s",e->date,duration);
    if(e->custom)d->custom_bytes=fc_custom_find_name(e->sha,custom,sizeof custom);
    for(;;){
#ifdef _WIN32
        int pending=fc_retention_tracked(e);
#else
        int pending=0;
#endif
        int linked=continuation(e);
        fc_replay_view view={.screen=FC_RECORDING,
            .info={custom[0]?custom:entry_name(e),mode,file,file_kind(e)},
            .status=linked?"LAX PART 2 NEEDS PART 1 AND CANNOT PLAY ALONE.":
                    pending<0?"CANNOT CHECK AUTO CLEANUP. REOPEN TO RETRY.":
                    pending?"KEEP THIS REPLAY TO EXCLUDE IT FROM AUTO CLEANUP.":NULL};
        fc_panel menu={"REPLAY DETAILS",body,2,0,{"PLAY REPLAY",marks},
            (linked?1u:0)|(d->count?0:2u)};
        if(pending>0)menu.labels[menu.rows++]="KEEP THIS REPLAY";
        menu.labels[menu.rows++]="BACK";
        int remove=menu.rows;
        menu.labels[menu.rows++]="DELETE REPLAY";
        int choice=choose_replay(menu,&view);
        if(choice==remove){
            if(confirm_delete(e))return DELETE_SELECTED;
            continue;
        }
        if(choice==0 && !linked)return watch(e,d,0,saved)?COPY_SAVED:UNCHANGED;
        if(choice==1){
            if(bookmarks(e,d,saved))return COPY_SAVED;
            continue;
        }
#ifdef _WIN32
        if(pending<=0 || choice!=2)return UNCHANGED;
        if(!fc_retention_keep(e)){
            notice("CANNOT KEEP REPLAY","CHECK FOLDER ACCESS AND TRY AGAIN.");
            return UNCHANGED;
        }
        notice("REPLAY KEPT","AUTO CLEANUP WILL LEAVE THIS FILE ALONE.");
#else
        return UNCHANGED;
#endif
    }
}
static int detail(const fc_replay_entry *e,fc_replay_entry *saved){
    /* Protect the original from cleanup by a second running game even
       while the viewer closes and the owner is publishing a new copy. */
    FILE *pin=fc_replay_pin(e);
    if(!pin){
        notice("CANNOT READ REPLAY","THIS FILE HAS CHANGED OR CANNOT BE OPENED.\n"
               "CHECK THE FILE AND TRY AGAIN.");
        return REFRESH_LIST;
    }
    fc_replay_details d;
    int action=UNCHANGED;
    if(fc_replay_inspect(pin,e,&d))action=opened_detail(e,&d,saved);
    else{
        int unfinished=e->status==FC_REPLAY_INCOMPLETE;
        char file[56];
        file_label(file,e);
        fc_replay_view view={.screen=FC_DAMAGED_RECORDING,
            .info={entry_name(e),unfinished?"THIS RECORDING HAS NO END MARKER.":
                   "THE FILE FAILED ITS PLAYBACK CHECKS.",file,file_kind(e)}};
        while(choose_replay((fc_panel){unfinished?"UNFINISHED REPLAY":"CANNOT READ REPLAY",e->date,
                            2,0,{"BACK","DELETE REPLAY"},0},&view)==1)
            if(confirm_delete(e)){action=DELETE_SELECTED;break;}
    }
    if(action!=DELETE_SELECTED){fclose(pin);return action;}
    int result=fc_replay_delete(e,pin);
    if(result==FC_DELETE_FAILED)
        notice("CANNOT DELETE REPLAY","THE FILE MAY BE READ ONLY, CHANGED OR IN USE.\n"
               "CHECK FOLDER ACCESS AND TRY AGAIN.");
    else{
        fprintf(stderr,"replay deleted saved=%u legacy=%u\n",e->saved,e->legacy);
        if(result==FC_DELETE_LEDGER_ERROR)
            notice("REPLAY DELETED","CANNOT UPDATE AUTO CLEANUP.\nCHECK REPLAY STORAGE AND FOLDER ACCESS.");
    }
    return REFRESH_LIST;
}
static void storage(void){
#ifdef _WIN32
    static const char *choice[]={"KEEP ALL","KEEP LATEST 100","KEEP LATEST 50","BACK"};
    const unsigned limits[]={0,100,50};
    for(;;){
        unsigned limit=fc_retention_limit();
        if(limit==FC_RETENTION_UNKNOWN){
            int choice=choose((fc_panel){"REPLAY STORAGE",
                "CANNOT CHECK THE CLEANUP SETTING.\nA PREVIOUS LIMIT MAY STILL APPLY.\n"
                "CHECK FOLDER ACCESS OR CLOSE OTHER GAME WINDOWS.",
                2,1,{"RETRY","BACK"},0});
            if(choice==0)continue;
            return;
        }
        int index=limit==50?2:limit==100?1:0;
        char body[360];
        snprintf(body,sizeof body,"CURRENT   %s",choice[index]);
        fc_replay_view view={.screen=FC_STORAGE,.selected=index};
        int pick=choose_replay((fc_panel){"REPLAY STORAGE",body,4,index,
            {choice[0],choice[1],choice[2],choice[3]},0},&view);
        if(pick<0 || pick==3 || index==pick)return;
        if(pick){
            snprintf(body,sizeof body,"AFTER %u NEW UNMARKED MATCHES, THE GAME WILL\n"
                 "PERMANENTLY DELETE THE OLDEST OF THESE AS\n"
                 "YOU RECORD MORE. YOU CAN TURN THIS OFF HERE.",limits[pick]);
            if(choose((fc_panel){"AUTO CLEANUP?",body,2,1,{"ENABLE CLEANUP","CANCEL"},0})!=0)continue;
        }
        if(!fc_retention_set(limits[pick]))
            notice("CANNOT SAVE SETTING","CHECK REPLAY FOLDER ACCESS AND TRY AGAIN.");
        else return;
    }
#else
    /* Only the Windows player has a retention ledger. */
#ifdef __APPLE__
    notice("REPLAY STORAGE","THIS MAC BUILD KEEPS ALL RECORDINGS.\nDELETE INDIVIDUAL FILES IN REPLAY DETAILS.");
#else
    notice("REPLAY STORAGE","THIS TEST BUILD KEEPS ALL RECORDINGS.\nDELETE INDIVIDUAL FILES IN REPLAY DETAILS.");
#endif
#endif
}
/* Keep one newest-first catalog. A filter and a page are views over
   those entries, so a change of focus never rescans a recording. */
enum { ALL, SAVED, CAMPAIGN, ASSAULT, CUSTOM, VIEWS };
static const char *const views[VIEWS]={"ALL","SAVED","CRIME WAR","ASSAULT","CUSTOM"};
typedef struct {
    unsigned first,rows,count,filter,shown[FC_REPLAY_LIMIT];
    const fc_replay_catalog *catalog;
} shelf;
static const fc_replay_entry *item(const shelf *s,unsigned row){
    return &s->catalog->entries[s->shown[s->first+row]];
}
static void filter(shelf *s){
    s->count=0;
    for(unsigned i=0;i<s->catalog->count;++i){
        const fc_replay_entry *e=&s->catalog->entries[i];
        unsigned group=e->custom?CUSTOM:e->mode?CAMPAIGN:ASSAULT;
        if(!s->filter || (s->filter==SAVED && e->saved) ||
           (e->status==FC_REPLAY_READY && group==s->filter))s->shown[s->count++]=i;
    }
}
static unsigned pick_filter(unsigned current){
    fc_panel menu={"SHOW REPLAYS","CHOOSE A GROUP OF RECORDINGS.",VIEWS+1,(int)current,{0},0};
    for(int i=0;i<VIEWS;i++)menu.labels[i]=views[i];
    menu.labels[VIEWS]="CANCEL";
    fc_panel_values values={.page=FC_SETTINGS_PICKER,.selected=(int)current};
    int choice=fc_panel_settings(&menu,&values,NULL,NULL);
    return (unsigned)choice<VIEWS?(unsigned)choice:current;
}
static void browse(fc_replay_catalog *catalog){
    fc_replay_scan(catalog);
    fprintf(stderr,"replay library entries=%u omitted=%u unreadable=%u\n",
            catalog->count,catalog->omitted,catalog->errors);
    shelf s={.catalog=catalog};
    filter(&s);
    unsigned focus=0;
    while(!fc_window_close_requested()){
        if(!catalog->count){
            fc_replay_view view={.screen=FC_EMPTY_LIBRARY,
                .status=catalog->errors?"CANNOT READ THE REPLAY FOLDER. CHECK ACCESS.":NULL};
            const char *subtitle=catalog->errors?"FOLDER UNAVAILABLE":"NO RECORDINGS YET";
            if(choose_replay((fc_panel){"REPLAYS",subtitle,2,0,
                             {"BACK TO MENU","REPLAY STORAGE"},0},&view)!=1)return;
            storage();
            continue;
        }
        unsigned n=s.count-s.first;
        s.rows=n>PAGE?PAGE:n;
        char descriptions[PAGE][64],position[24],body[80];
        if(!s.count)snprintf(body,sizeof body,"NO MATCHING REPLAYS");
        else if(s.count<=PAGE)snprintf(body,sizeof body,"%u RECORDING%s",s.count,s.count==1?"":"S");
        else snprintf(body,sizeof body,"%u - %u OF %u     NEWEST FIRST",s.first+1,s.first+s.rows,s.count);
        fc_panel menu={"REPLAYS",body,0,(int)focus,{0},0};
        fc_replay_view view={.screen=FC_LIBRARY,.list={.count=(int)s.rows},
            .status=catalog->omitted?"SHOWING THE NEWEST 512 FILES.":
                    catalog->errors?"SOME FILES COULD NOT BE OPENED.":NULL};
        for(unsigned i=0;i<s.rows;++i){
            const fc_replay_entry *e=item(&s,i);
            const char *description;
            if(e->status==FC_REPLAY_READY){
                describe(descriptions[i],sizeof descriptions[i],e);
                description=descriptions[i];
            }else description="CANNOT PLAY THIS RECORDING";
            const char *tag=e->saved?"SAVED COPY":e->legacy?"LEGACY":"";
            if(continuation(e))tag=e->saved?"SAVED   NEEDS PART 1":"NEEDS PART 1";
            view.list.item[i]=(fc_replay_caption){description,e->date,tag,e->saved,
                                                  e->status!=FC_REPLAY_READY};
            menu.labels[menu.rows++]=entry_name(e);
        }
        fc_panel_values values={.page=FC_SETTINGS_REPLAY,.replay=&view};
        int show=menu.rows,page=-1;
        values.row[show]=views[s.filter];
        menu.labels[menu.rows++]="SHOW";
        unsigned pages=(s.count+PAGE-1)/PAGE;
        if(pages>1){
            page=menu.rows;
            snprintf(position,sizeof position,"%u / %u",s.first/PAGE+1,pages);
            values.row[page]=position;
            menu.labels[menu.rows++]="PAGE";
        }
        int manage=menu.rows;
        menu.labels[menu.rows++]="REPLAY STORAGE";
        menu.labels[menu.rows++]="BACK TO MENU";
        fprintf(stderr,"replay view=%s page=%u shown=%u count=%u\n",
                views[s.filter],s.first/PAGE+1,s.rows,s.count);
        int action=fc_panel_settings(&menu,&values,NULL,NULL);
        if(action<0)return;
        int choice=action%FC_REVERSE,back=action/FC_REVERSE==1;
        if(choice==show){
            unsigned picked=action<FC_REVERSE?pick_filter(s.filter):(s.filter+(back?VIEWS-1:1))%VIEWS;
            if(picked==s.filter){focus=(unsigned)show;continue;}
            s.filter=picked;
            s.first=0;
            filter(&s);
            focus=s.count>PAGE?PAGE:s.count;
            continue;
        }
        if(action>=FC_REVERSE || choice==page){
            if(pages>1){
                if(choice!=page)fc_panel_click();
                s.first=((s.first/PAGE+(back?pages-1:1))%pages)*PAGE;
                n=s.count-s.first;
                focus=choice==page?(n>PAGE?PAGE:n)+1:0;
            }
            continue;
        }
        if(choice==menu.rows-1)return;
        focus=(unsigned)choice;
        if(choice==manage){storage();continue;}
        fc_replay_entry target=*item(&s,focus);
        int change=detail(item(&s,focus),&target);
        if(change!=UNCHANGED){
            /* Prefer the saved copy or the still-present selection. After
               deletion keep the row, falling back one on the last page. */
            unsigned pos=change==COPY_SAVED?0:s.first+focus;
            fc_replay_scan(catalog);
            s.first=0;
            filter(&s);
            for(unsigned i=0;i<s.count;++i){
                const fc_replay_entry *e=item(&s,i);
                if(e->file_id==target.file_id && e->volume==target.volume){pos=i;break;}
            }
            if(pos>=s.count)pos=s.count?s.count-1:0;
            s.first=pos/PAGE*PAGE;
            focus=pos-s.first;
        }
    }
}
void fc_watch_library_poll(void){
    if(!fc_mainmenu_take_replays() || fc_watching() || fc_window_close_requested())
        return;
    fc_replay_catalog *catalog=calloc(1,sizeof *catalog);
    if(catalog){
        browse(catalog);
        free(catalog);
    }else notice("REPLAYS","OUT OF MEMORY. CLOSE THE MENU AND TRY AGAIN.");
    fc_frontend_blur();
}
