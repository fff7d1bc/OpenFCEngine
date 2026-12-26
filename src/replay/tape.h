/* A replay T row supplies time and the actions published for both players.
   Restore the clock and delta first. Publish actions after key binding and
   quick Escape, before the timed consumers. The world still simulates each
   update, including scripts, AI decisions and contacts between actors. */
#if defined(FC_DESKTOP_PLAYER)
#include "gameplay/rewrite_session_layout.h"
#include "rendering/hud/rewrite_radio_layout.h"
#include "gameplay/missions/mission_slots.h"
#include "platform/stock.h"
#include "tape_io.h"
static const char *tape_follow;
static int tape_following;
/* The breakup initializer leaves the max-health halfword in recycled
 * storage. Keep the low half read by the scheduler. Legacy recordings
 * compare both halves, including any previous contents. */
static uint32_t tape_actor_health(int debris,unsigned kind,uint32_t method,uint32_t word){
    return debris && kind==4 && method==0x429910 ? word&0xffffu : word;
}
#include "ui/rewrite_setup_layout.h"
#include "input/rewrite_input_layout.h"
#include "replay_menu.h"
#include "ui/developer.h"
static int tape_policy,tape_enabled,tape_pending,tape_clock,tape_input;
static unsigned tape_visual,tape_tick,tape_max_uid,tape_player,tape_return_at;
static unsigned tape_dialog_tick;
static int tape_camera_edits;
static int tape_closed_paused;
static unsigned tape_seeds[8],tape_seed_count;
static char tape_exe[65];
static uint8_t tape_initial[FC_SAVE_BYTES];
_Static_assert(FC_CARRY_COUNT==sizeof reader.carry/sizeof *reader.carry,"replay carry fields");
static char tape_carry[sizeof " carry="+8*FC_CARRY_COUNT];
static int tape_pads,tape_spawns,tape_debris;
#include "tape_observations.h"
/* Write an extension only for non-default starts or explicit changes in
   Pause. Manual choices follow directly from the recorded button edges. */
static void tape_camera_suffix(char *suffix,int resume){
    fc_camera_options pair[]={fc_camera_get(0),fc_camera_get(1)};
    int include;
    if(reader.file)include=resume?strstr(tape_fields(&reader)," cameras=")!=NULL:reader.has_cameras;
    else if(resume)include=tape_camera_edits;
    else include=!fc_camera_equal(pair[0],fc_camera_defaults()) ||
                 !fc_camera_equal(pair[1],fc_camera_defaults());
    *suffix=0;
    if(include){
        memcpy(suffix," cameras=",9);
        tape_encode_cameras(suffix+9,pair);
    }
    tape_camera_edits=0;
}
int fc_record_policy(void){return tape_policy;}
void fc_record_configure(int policy){
    tape_policy=reader.file?FC_RECORD_OFF:policy;
    tape_enabled=tape_policy==FC_RECORD_ALWAYS;
    fprintf(stderr,"record matches=%d\n",tape_policy);
}
void fc_record_answer(int yes){
    if(tape_policy!=FC_RECORD_ASK || reader.file)return;
    tape_enabled=!!yes;
    fprintf(stderr,"record answer=%d\n",tape_enabled);
}
int fc_record_status(void){
    if(tape_last_failure || (writer.thread && SDL_GetAtomicInt(&writer.failed)))return -1;
    return !!writer.thread;
}
void fc_record_bookmark(void){
    if(writer.thread)fprintf(stderr,"recording bookmark tick=%u\n",tape_tick);
    tape_row('E',"tick=%u kind=mark",tape_tick);
}
int fc_assist_command(unsigned id){
    if(!fc_dev_apply(id))return 0;
    tape_row('A',"tick=%u action=%u",tape_tick,id);
    return 1;
}
int fc_replay_load(void){
    if(!reader.file || reader.loaded || !MEM8(0x498d10) || MEM32(0x498d00)!=PC_PROGRESS) return 0;
    memcpy(hle_ptr(PC_PROGRESS),reader.progress,FC_SAVE_BYTES);
    if(reader.custom)MEM8(pc_pa_fusion_flag())=MEM8(pc_pa_plasma_flag())=1;
    MEM8(0x499628)=1;reader.loaded=1;
    return 1;
}
static void tape_begin(void) {
    tape_pending=1;tape_seed_count=0;
    memcpy(tape_initial,hle_ptr(PC_PROGRESS),FC_SAVE_BYTES);
    /* MODE changes player count and MAP resets both loadouts before the
       mission archive opens. The menu copies them into progress afterwards.
       Only fix the new recording. Replays retain the supplied header. */
    if(reader.file)return;
    uint32_t players=MEM32(PC_PLAYER_COUNT),world=MEM32(PC_SESSION);
    if(players==1 || players==2)tape_initial[FC_SAVE_PLAYERS]=(uint8_t)players;
    if(world)for(unsigned i=0;i<2;i++){
        fc_snapshot_loadout(tape_initial,i,
                            MEM32(world+pc_session_weapon_offset(i,FC_WEAPON_GUN)),
                            MEM32(world+pc_session_weapon_offset(i,FC_WEAPON_HEAVY)),
                            MEM32(world+pc_session_weapon_offset(i,FC_WEAPON_SPECIAL)));
    }
}
/* 0045aa90 allocates G once per process. 00457410 resets users/timers
 * but G[25] survives until a delayed PA grant. On PA -> Crime War even
 * G[26] and the four control words can survive. Opening the mission file
 * precedes 00405e60 and script evaluation. Never infer these from P rows. */
static void tape_initial_words(void) {
    tape_carry[0]=0;
    if(reader.file && !reader.has_carry)return;
    uint32_t world=MEM32(PC_SESSION);
    if(!world){
        if(reader.file)hle_fatal("missing replay initialization boundary");
        fprintf(stderr,"recording without prior mission words\n");
        return;
    }
    memcpy(tape_carry," carry=",7);
    for(unsigned i=0;i<FC_CARRY_COUNT;i++){
        uint32_t address=pc_session_carry(world,i);
        if(tape_following){
            if(MEM32(address)!=reader.carry[i])hle_fatal("replay reload state mismatch at word %u",fc_carry_words[i]);
        }else if(reader.file)MEM32(address)=reader.carry[i];
        snprintf(tape_carry+7+8*i,9,"%08x",MEM32(address));
    }
}
static void tape_seed(void){
    if(!tape_pending && !tape_running())return;
    unsigned seed=A32(0);
    if(reader.file){
        if(sscanf(tape_next('S'),"seed=%u",&seed)!=1) hle_fatal("missing replay seed");
        MEM32(g_esp+4)=seed;
    }
    if(writer.thread)tape_row('S',"seed=%u",seed);
    else if(tape_pending && tape_seed_count<8)tape_seeds[tape_seed_count++]=seed;
}
static void tape_open(const char *archive,const char *sha,unsigned id){
    /* A failed writer remains visible until leaving that mission. A
       deliberate skip on the next one should show its own status. */
    if(!reader.file)tape_last_failure=0;
    if(!reader.file && !tape_enabled)return;
    if(!reader.file && fc_custom_active() && MEM8(PC_SAVE_PLAYERS)!=1){
        fprintf(stderr,"custom recording skipped players=%u\n",MEM8(PC_SAVE_PLAYERS));
        tape_pending=0;
        return;
    }
    if(reader.file && (reader.started || strcmp(archive,reader.archive) || strcmp(sha,reader.sha)))
        hle_fatal("replay archive mismatch %s",archive);
    if(!tape_pending)tape_begin();
    if(tape_following && memcmp(tape_initial,reader.progress,sizeof tape_initial))
        hle_fatal("replay reload progress mismatch");
    tape_initial_words();
    char progress[2*FC_SAVE_BYTES+1];
    for(int i=0;i<FC_SAVE_BYTES;i++)snprintf(progress+2*i,3,"%02x",tape_initial[i]);
    if(!fc_watching() && !tape_open_writer("OpenFCEngine-replays",id)){
        tape_last_failure=1;
        tape_pending=tape_seed_count=0;
        fprintf(stderr,"recording failed to open\n");
        if(reader.file) hle_fatal("replay comparison log unavailable");
        return;
    }
#ifdef _WIN32
    if(!probe && !reader.file && writer.thread)writer.retention=fc_retention_start();
#endif
    tape_visual=tape_tick=tape_max_uid=tape_player=0;
    tape_dialog_tick=tape_closed_paused=0;
    tape_pads=reader.file?reader.pads:!tape_initial[FC_SAVE_MODE];
    /* Keep historical playback evidence exact, including old omissions. */
    tape_spawns=reader.file?reader.spawns:1;
    tape_debris=reader.file?reader.debris:1;
    char cameras[sizeof " cameras="+TAPE_CAMERA_DIGITS];
    tape_camera_suffix(cameras,0);
    tape_row('H',"version=1 exe=%s archive=%s sha=%s progress=%s%s%s%s%s%s%s%s",tape_exe,archive,sha,progress,
             (reader.file?reader.assisted:fc_assisted_progress())?" assisted=1":"",
             tape_carry,tape_pads?" pads=1":"",fc_custom_active()?" custom=1":"",
             tape_spawns?" spawns=1":"",tape_debris?" debris=1":"",cameras);
    for(unsigned i=0;i<tape_seed_count;i++)tape_row('S',"seed=%u",tape_seeds[i]);
    tape_seed_count=0;tape_pending=0;
    if(reader.file)reader.started=1;
}
/* The next visit shares this process. Keep the game's own progress and
 * surviving mission words. tape_open checks both before script loading. */
static void tape_advance(void){
    char exe[sizeof reader.exe];
    memcpy(exe,reader.exe,sizeof exe);
    fclose(reader.file);
    memset(&reader,0,sizeof reader);
    if(!tape_read_header(tape_follow) || strcmp(exe,reader.exe))
        hle_fatal("invalid replay continuation or source build");
    tape_follow=NULL;
    tape_following=1;
    reader.loaded=1;
}
/* Linked campaign retries are limited to stock, single-archive slots.
 * The separate Lax1 -> Lax2 transition is driven by a successful result. */
static int tape_cw_stock(unsigned slot){
    const char *name=fc_slot_file(FC_MENU_CAMPAIGN,slot);
    if(!name || slot==FC_LAX_SLOT || strcmp(name,reader.archive))return 0;
    for(unsigned i=0;i<sizeof stock_files/sizeof *stock_files;i++){
        const char *path=stock_files[i].path;
        if(!strncmp(path,"missions/",9) && !strcmp(path+9,name))
            return !strcmp(stock_files[i].sha,reader.sha);
    }
    return 0;
}
/* Both results return status 2. At 409630 the old tape has ended and
 * the game still owns the queued path and the next setup. PA can change
 * level. A CW retry reopens the same campaign slot. */
static void tape_retry(unsigned mode,unsigned phase,volatile uint8_t *queued){
    if(!reader.file || !reader.finished)return;
    int campaign=mode==FC_MENU_CAMPAIGN && phase==FC_PHASE_RETRY;
    if(!campaign && !(mode==FC_MENU_ASSAULT && phase==FC_PHASE_RELOAD))return;
    if(campaign && (!reader.started || reader.progress[FC_SAVE_MODE]!=FC_MENU_CAMPAIGN))
        hle_fatal("invalid CW replay retry");
    const char *action=campaign?"CW retry":"PA reload";
    if(!tape_follow){
        /* 45af93 returns to the menu if there is no queued archive. */
        *queued=0;
        fprintf(stderr,"replay ended before %s\n",action);
        return;
    }
    unsigned slot=reader.progress[FC_SAVE_CW];
    if(campaign && (reader.custom || !reader.has_carry || !tape_cw_stock(slot)))
        hle_fatal("invalid CW replay retry source");
    char archive[sizeof reader.archive],sha[sizeof reader.sha];
    memcpy(sha,reader.sha,sizeof sha);
    int custom=reader.custom;
    memcpy(archive,reader.archive,sizeof archive);
    tape_advance();
    if(strcmp(archive,reader.archive) || reader.progress[FC_SAVE_MODE]!=mode ||
       custom!=reader.custom || strcmp(sha,reader.sha) ||
       (campaign && (!reader.has_carry || reader.progress[FC_SAVE_CW]!=slot)))
        hle_fatal("invalid %s replay continuation",campaign?"CW":"PA");
    fprintf(stderr,"replay following %s archive=%s\n",action,reader.archive);
}
static void tape_close(const char *reason,const char *outcome){
    if(!tape_running())return;
    /* A real viewer stop is not a recorded game event. Only a scripted
       close posted after consuming Z should validate the window boundary. */
    if(fc_watching() && (fc_watch_stopping() || (!reader.close_posted &&
       (!strcmp(reason,"window-close") || !strcmp(reason,"exit")))))return;
    if(reader.file){
        if(fc_watching() && (reader.tick!=reader.samples || reader.observed!=reader.states))
            hle_fatal("incomplete replay at %u of %u",reader.tick,reader.samples);
        if(reader.close_tick){
            if(!reader.close_posted || reader.close_tick!=tape_tick ||
               strcmp(reader.close_reason,reason) || reader.close_in_pause!=tape_closed_paused)
                hle_fatal("replay did not reach its close boundary at %u",tape_tick);
        }else tape_expect_end(tape_tick,reason,0);
    }
    tape_row('Z',"tick=%u reason=%s%s",tape_tick,reason,tape_closed_paused?" pause=1":"");
    tape_stop_writer();
    tape_pending=tape_clock=tape_input=0;
    if(reader.file){
        if(tape_last_failure)hle_fatal("replay comparison log failed");
        if(reader.close_posted)fprintf(stderr,"replay endpoint tick=%u reason=%s\n",tape_tick,reason);
        fprintf(stderr,"replay ended tick=%u reason=%s expected=%s\n",tape_tick,reason,tape_fields(&reader));
        reader.finished=1;
        tape_return_at=SDL_GetTicks();
        if(fc_watching())fc_watch_finish(1);
        /* Opening Lax2 closes Lax1. This is the game's transition, with
         * no trip through the menu and no second Load Game command. */
        if(tape_follow && !strcmp(reason,"change") && !strcmp(reader.archive,"Lax1")){
            if(!outcome || strcmp(outcome,"success") ||
               !fc_lax_slot(reader.progress[FC_SAVE_MODE],reader.progress[FC_SAVE_CW]) || !reader.has_carry)
                hle_fatal("invalid LAX replay transition");
            tape_advance();
            if(strcmp(reader.archive,"Lax2") ||
               !fc_lax_slot(reader.progress[FC_SAVE_MODE],reader.progress[FC_SAVE_CW]) || !reader.has_carry)
                hle_fatal("invalid LAX replay continuation");
            fprintf(stderr,"replay following LAX continuation archive=%s\n",reader.archive);
        }
    }
}
static void tape_command_input(void) {
    if(!tape_running())return;
    if(reader.close_tick && tape_tick>=reader.close_tick)hle_fatal("missed replay close at %u",tape_tick);
    if(!tape_tick && reader.file){
        fprintf(stderr,"replay load batches=%u/%u deferred=%u\n",reader.batch_index,reader.batch_count,reader.held);
        if(reader.batch_index!=reader.batch_count)hle_fatal("replay load incomplete");
    }
    tape_tick++;tape_input=1;
    if(!reader.file)return;
    if(sscanf(tape_next('T'),"tick=%u clock=%u delta=%u a=%u b=%u other=%u",&reader.tick,&reader.clock,
            &reader.delta,&reader.a,&reader.b,&reader.other)!=6 || reader.tick!=tape_tick)hle_fatal("bad replay sample");
    if(fc_watching())fc_watch_step(tape_tick,reader.delta);
    MEM32(PC_MISSION_CLOCK)=reader.clock;
    MEM32(0x511e54)=reader.other;
    MEM32(PC_MISSION_DELTA)=reader.delta;
}
static void tape_publish(void){
    if(!tape_input)return;
    tape_input=0;
    if(reader.file){
        MEM32(pc_input_word(0))=reader.a;
        MEM32(pc_input_word(1))=reader.b;
    }
    tape_row('T',"tick=%u clock=%u delta=%u a=%u b=%u other=%u",tape_tick,MEM32(PC_MISSION_CLOCK),
        MEM32(PC_MISSION_DELTA),MEM32(pc_input_word(0)),MEM32(pc_input_word(1)),MEM32(0x511e54));
}
/* Map exit, unlike normal input, publishes a fresh clock after the T row.
   New recordings carry that exact value. Old files have only the next T
   clock and the elapsed step measured from this instant. Recover the
   previous clock from those two inputs. Never use a P result to steer play.
   A capped step is an estimate. A terminal map exit has no following T. */
static unsigned tape_legacy_map_clock(void){
    fpos_t position;
    if(fgetpos(reader.file,&position))hle_fatal("replay clock position");
    unsigned rows=reader.rows;
    char saved[TAPE_LINE];
    memcpy(saved,reader.buffer,sizeof saved);
    unsigned resume=reader.clock;
    int c;
    while((c=tape_read_row(&reader))>0 && c!='Z'){
        if(c!='T')continue;
        unsigned tick,clock,delta;
        if(sscanf(tape_fields(&reader),"tick=%u clock=%u delta=%u",&tick,&clock,&delta)!=3 ||
           tick!=reader.tick+1 || delta>60)hle_fatal("bad replay clock lookahead");
        resume=clock-delta;
        break;
    }
    if(c<=0 || fsetpos(reader.file,&position))hle_fatal("replay clock restore");
    memcpy(reader.buffer,saved,sizeof saved);
    reader.rows=rows;
    return resume;
}
unsigned fc_replay_map_clock(unsigned live){
    if(!tape_running() || !tape_tick)return live;
    unsigned clock=live;
    if(reader.file){
        if(reader.map_clocks){
            if(!tape_decode_map_clock(tape_next('R'),reader.tick,&clock))
                hle_fatal("replay map clock mismatch at %u",reader.tick);
        }else clock=tape_legacy_map_clock();
        fprintf(stderr,"replay map-clock tick=%u source=%s clock=%u live=%u\n",reader.tick,
                reader.map_clocks?"recorded":"legacy",clock,live);
    }
    if(!reader.file || reader.map_clocks)
        tape_row('E',"tick=%u kind=map-clock clock=%u",tape_tick,clock);
    return clock;
}
static void tape_state(void){
    if(!tape_running())return;
    uint32_t p=MEM32(PC_PLAYER_ACTORS),g=MEM32(PC_SESSION),cam=MEM32(0x511f48);
    uint32_t actor=MEM32(0x50e400),h=2166136261u,newest=tape_max_uid;
    if(!g)return;
    if(reader.file)reader.observed++;
    if(!writer.thread && !fc_watching())return;
    char position[sizeof tape_live.position];
    snprintf(position,sizeof position,"tick=%u phase=%u x=%d y=%d z=%d hp=%d funds=%d enemy=%d ground=%d air=%d owners=%u,%u,%u,%u",
        tape_tick,MEM32(PC_PHASE),p?(int)MEM32(p+0x58):0,p?(int)MEM32(p+0x54):0,p?(int)MEM32(p+0x50):0,p?(int16_t)MEM16(p+0x1c):0,
        (int)MEM32(g+100),(int)MEM32(g+104),(int)MEM32(g+108),(int)MEM32(g+112),
        MEM32(g+160),MEM32(g+164),MEM32(g+168),MEM32(g+172));
    uint32_t rng1,rng2;
    tape_v1_rng(&rng1,&rng2);
    if(!writer.thread){
        tape_live.tick=tape_tick;
        strcpy(tape_live.position,position);
        snprintf(tape_live.rng,sizeof tape_live.rng," rng1=%08x rng2=%08x",rng1,rng2);
        return;
    }
    /* The factory increments 4a2914 before assigning actor+8. A player
       death temporarily tags two existing IDs with 0x00800000. They
       still contribute their raw values to the actor hash below. */
    const uint32_t allocated=tape_spawns?MEM32(0x4a2914):UINT32_MAX;
    unsigned count=0;
    for(;actor && count<4096;count++,actor=MEM32(actor)){
        unsigned id=MEM16(actor+0x14)&32767,uid=MEM32(actor+8);
        if(!uid)continue;
        /* Compare every actor with the previous tick, even if this
           list contains several new IDs in descending order. */
        if(uid<=allocated && uid>tape_max_uid){
            if(uid>newest)newest=uid;
            if(tape_tick>1)tape_row('E',"tick=%u kind=spawn id=%u class=%u team=%u uid=%u",
                tape_tick,id,MEM8(actor+0x16),MEM8(actor+0x18),uid);
        }
        /* Keep a one-time field trace when replaying offline. This identifies
           the first differing actor without growing a player's recording. */
        if(reader.file && tape_tick==1){
            fprintf(stderr,"initial actor slot=%u uid=%u id=%u class=%u team=%u health=%08x pos=%08x,%08x,%08x queue=",
                count,uid,id,MEM8(actor+0x16),MEM8(actor+0x18),MEM32(actor+0x1c),
                MEM32(actor+0x50),MEM32(actor+0x54),MEM32(actor+0x58));
            for(unsigned j=0;j<4 && MEM8(actor+12+j*2);j++)
                fprintf(stderr,"%04x",MEM16(actor+12+j*2));
            fputc('\n',stderr);
        }
        /* Queue terminates at the first zero command. Unoccupied payload
           and padding bytes can contain previous allocations. */
        for(unsigned j=0;j<4;j++){
            unsigned q=actor+12+2*j;
            if(!MEM8(q))break;
            h=tape_mix(h,MEM16(q));
        }
        unsigned kind=MEM8(actor+0x16);
        h=tape_mix(h,id);h=tape_mix(h,kind);h=tape_mix(h,MEM8(actor+0x18));
        h=tape_mix(h,uid);
        h=tape_mix(h,tape_actor_health(tape_debris,kind,MEM32(actor+4),MEM32(actor+0x1c)));
        h=tape_mix(h,MEM32(actor+0x50));h=tape_mix(h,MEM32(actor+0x54));h=tape_mix(h,MEM32(actor+0x58));
    }
    tape_max_uid=newest;
    tape_player=p;
    tape_row('P',"%s actors=%08x count=%u rng1=%08x rng2=%08x camera=%d",
        position,h,count,rng1,rng2,cam?(int)MEM32(cam+0x1c):0);
}
/* Observe 004359f1's published notification, never invoke 00416df0
 * (the getter can start audio). The current frame can be suppressed by
 * the HUD, so this is timing context only, separate from gameplay. */
static int tape_read_word(uint32_t address,uint32_t *out){
    if(address<0x400000 || address>0x7efffffc)return 0;
    uintptr_t at=(uintptr_t)hle_ptr(address);
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION m;
    if(!VirtualQuery((void *)at,&m,sizeof m) || m.State!=MEM_COMMIT ||
       (m.Protect&(PAGE_NOACCESS|PAGE_GUARD)) ||
       at+4>(uintptr_t)m.BaseAddress+m.RegionSize)return 0;
#else
    winport_read_cache cache={0};
    if(!winport_readable(&cache,(void *)at,4))return 0;
#endif
    memcpy(out,(const void *)at,4);
    return 1;
}
static int tape_media_frame(void){
    uint32_t frame=MEM32(PC_RADIO_FRAME),data,count;
    if(!frame || !tape_read_word(MEM32(STREAM_IMAGE),&data) ||
       !tape_read_word(data,&count) || !count || count>256 || frame<data+PC_RADIO_HEADER_BYTES)return -1;
    uint32_t offset=frame-data-PC_RADIO_HEADER_BYTES;
    unsigned index=offset/PC_RADIO_FRAME_BYTES;
    return offset%PC_RADIO_FRAME_BYTES || index>=count?-1:(int)index;
}
static void tape_video(const uint8_t *px,int w,int h,int pitch,int bpp,unsigned us){
    if(!writer.thread || bpp!=16 || !tape_tick || tape_visual==tape_tick)return;
    tape_visual=tape_tick;
    if(tape_tick>1 && tape_tick%15 && !(reader.file && run && getenv("FC_SHOTS")))return;
    uint32_t hash=2166136261u;
    for(int y=0;y<h;y+=2)for(int x=0;x<w;x+=2)hash=tape_mix(hash,((const uint16_t*)(px+pitch*y))[x]);
    if(tape_tick==1 || tape_tick%15==0)
        tape_row('F',"tick=%u hash=%08x us=%u media_id=%u media_frame=%d media_origin=%u media_flags=%u",
                 tape_tick,hash,us,MEM32(PC_RADIO_STREAM),tape_media_frame(),MEM32(STREAM_FRAME_START),MEM8(STREAM_STATE));
    if(reader.file && run && getenv("FC_SHOTS")){
        const char *s=getenv("FC_SHOTS");
        while(s && *s){
            if(strtoul(s,NULL,10)==tape_tick){
                char path[2048];
                snprintf(path,sizeof path,"%s/sample-%07u.bmp",run,tape_tick);
                SDL_Surface *bmp=SDL_CreateSurfaceFrom(w,h,SDL_PIXELFORMAT_RGB565,(void*)px,pitch);
                if(!bmp || !SDL_SaveBMP(bmp,path))hle_fatal("replay image capture");
                SDL_DestroySurface(bmp);break;
            }
            s=strchr(s,','); if(s)s++;
        }
    }
}
static void tape_drive(unsigned ms){
    static replay_menu menu;
    unsigned age=(Uint32)SDL_GetTicks()-tape_return_at;
    int watch=fc_watching();
    int action=replay_menu_action(ms,age,reader.loaded,reader.started,reader.finished,
                                  tape_pending || tape_following,watch);
    if(!action && !menu.action)return;
    int x=0,y=0;
    int ready=action && fc_frontend_replay_target(reader.loaded,reader.finished,&x,&y);
    int event=replay_menu_step(&menu,ms,frames,action,ready,x,y,watch);
    if(event<0)hle_fatal("replay menu did not accept action=%d after %u attempts",action,menu.attempts);
    if(event==0x200)fprintf(stderr,"replay menu action=%d attempt=%u frame=%u elapsed=%u\n",
                            action,menu.attempts,frames,ms);
    if(event>0)hle_input_mouse(event,menu.x,menu.y);
}
#endif
