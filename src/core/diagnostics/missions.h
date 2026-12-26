/* Session telemetry. Observe a successful archive open, not just the
   frontend selection. Global update numbers stay monotonic across missions. */
#include "gameplay/missions/mission_slots.h"
#include "gameplay/rewrite_session_layout.h"
#include "core/diagnostics/presentation.h"
#ifdef FC_DESKTOP_PLAYER
int fc_file_identity(const char *,char [65]);
uint32_t fc_read_handle(int);
void fc_process_snapshot(void);
void fc_audio_snapshot(void);
void fc_audio_instrument(void);
void fc_audio_mark(const char *,unsigned,unsigned);
#endif
static struct {
    unsigned id,active,live,play_input,visible,leaving,first,submitted,slowest,last,phase;
    unsigned intervals, over33, over50, over100, slow_update, slow_tape;
    unsigned update_sample,has_update,update_intervals,frame_update_draw_us;
    uint64_t elapsed_us,update_draw_us,draw_submit_us;
    FcOutputTiming output;
    const char *archive,*outcome;
} visit;

static void audio_point(const char *point) {
#ifdef FC_DESKTOP_PLAYER
    if(run) fc_audio_mark(point,updates,visit.id);
#else
    (void)point;
#endif
}
static void visit_snapshot(const char *point) {
#ifdef FC_DESKTOP_PLAYER
    if(!run) return;
    audio_point(point);
    unsigned handles=0,files=0,threads=0;
    /* host_lite.c uses 4096 slots at offset 0x100, under the guest lock. */
    for(unsigned i=1;i<4096;i++){
        int type=hle_handle_type(0x100+4*i);
        handles+=type!=0;
        files+=type==HLE_H_FILE;
        threads+=type==HLE_H_THREAD;
    }
    fprintf(stderr,"resources visit=%u point=%s handles=%u files=%u threads=%u ",
            visit.id,point,handles,files,threads);
    fc_audio_snapshot();
    fc_process_snapshot();
#else
    (void)point;
#endif
}
static inline unsigned visit_mean_update_draw_us(void) {
    return visit.update_intervals?(unsigned)(visit.update_draw_us/visit.update_intervals):0;
}
static void visit_close(const char *reason) {
    if(!visit.active) return;
    fprintf(stderr,"visit-timing id=%u intervals=%u mean_us=%u over33=%u over50=%u over100=%u worst_update=%u worst_tape=%u\n",
            visit.id,visit.intervals,visit.intervals?(unsigned)(visit.elapsed_us/visit.intervals):0,
            visit.over33,visit.over50,visit.over100,visit.slow_update,visit.slow_tape);
#ifdef FC_DESKTOP_PLAYER
    if(visit.intervals)fprintf(stderr,"visit-stages id=%u intervals=%u mean_update_draw_us=%u mean_draw_submit_us=%u update_intervals=%u\n",
        visit.id,visit.intervals,visit_mean_update_draw_us(),
        (unsigned)(visit.draw_submit_us/visit.intervals),visit.update_intervals);
    fc_output_report(&visit.output,visit.id);
    fc_scene_report(visit.id);
#endif
    fprintf(stderr,"visit-end id=%u archive=%s reason=%s phase=%u updates=%u frames=%u worst_us=%u\n",
            visit.id,visit.archive,reason,visit.phase,visit.live?updates-visit.first+1:0,
            visit.submitted,visit.slowest);
#ifdef FC_DESKTOP_PLAYER
    if(!fc_watching())fc_scene_clear();
    fc_report_finish();
    tape_close(reason,visit.outcome);
    if(!reader.file)fc_frontend_flush_camera();
    if(fc_watching())fc_scene_clear();
    if(strcmp(reason,"retry"))fc_custom_release();
    fc_dev_reset();
#endif
    visit.active=0;
}
static void visit_open(const char *name) {
    if(visit.active && visit.archive==name) return;
    visit_close("change");
#ifdef FC_DESKTOP_PLAYER
    /* A standalone Lax1 ends on the automatic handoff. The viewer will
       exit at the next event pump and must not begin a second visit. */
    if(fc_watching() && reader.finished)return;
#endif
    unsigned id=visit.id+1;
    memset(&visit,0,sizeof visit);
    visit.id=id;
    visit.active=1;
    visit.archive=name;
    char sha[65]="unknown";
    const char *suffix="";
#ifdef FC_DESKTOP_PLAYER
    const char *custom=fc_custom_digest(name);
    if(custom){
        strcpy(sha,custom);
        /* Even an old untagged REACTOR replay may resolve by content.
           Report where bytes came from here, but retain its original
           untagged header when comparing the recording. */
        suffix=" custom=1";
    }else{
        char path[64];
        snprintf(path,sizeof path,"missions/%s",name);
        fc_file_identity(path,sha);
    }
    tape_open(name,sha,id);
    if(!reader.file)fc_report_visit(id,name,sha);
#endif
    fprintf(stderr,"visit-open id=%u archive=%s sha256=%s ms=%u%s\n",id,name,sha,(Uint32)SDL_GetTicks()-start,suffix);
}
static void observe_file(void) {
    const char *path=ASTR(0), *base=path;
    if(path) for(const char *p=path;*p;p++) if(*p=='/' || *p=='\\') base=p+1;
    const char *hit=base && base!=path?fc_archive_name(base):NULL;
#ifdef FC_DESKTOP_PLAYER
    if(fc_custom_digest(hit) && base-path>=9 && !_strnicmp(base-9,"missions",8) &&
       (base-path==9 || base[-10]=='\\' || base[-10]=='/')){
        int read_only=!(A32(1)&0x40000000u) && A32(4)==3;
        uint32_t handle=fc_read_handle(read_only?fc_custom_open():-1);
        fprintf(stderr,"custom open archive=%s ok=%d\n",hit,handle!=UINT32_MAX);
        if(handle!=UINT32_MAX)visit_open(hit);
        RET(handle,7);
    }
#endif
    for(const win32hle_shim *s=win32hle_kernel32_ext;s->name;s++) {
        if(strcmp(s->name,"CreateFileA")) continue;
        s->fn();
        int opened=g_eax!=UINT32_MAX && g_eax;
        if(hit && opened) visit_open(hit);
        return;
    }
    hle_fatal("missing CreateFileA shim");
}
static int visit_update(void) {
    if(!visit.active) return 0;
    visit.update_sample=samples;
    visit.has_update=1;
    visit.phase=MEM32(0x511fb8);
    if(visit.live) return 0;
    visit.live=1;
    visit.first=updates;
    uint32_t entity=MEM32(0x511fd0),world=MEM32(0x511f80);
#ifdef FC_DESKTOP_PLAYER
    fc_scene_prepare_textures();
    fc_visit_label(MEM32(world+0x4c));
    /* The archive can open before the final player count is published.
       Report shortcuts become active here, with the live bindings. */
    if(!reader.file){
        int split=MEM8(PC_SAVE_PLAYERS)==2;
        fc_pad_reserve_f8(fc_gameplay_uses_f8(split));
        if(fc_pad_report_key()==SDL_SCANCODE_F9)
            fprintf(stderr,"keyboard report=F9 players=%d reason=F8-in-play\n",1+split);
    }
#endif
    fprintf(stderr,"visit-live id=%u tick=%u mode=%u pa=%u cw=%u difficulty=%u player=%x actor=%u state=",
            visit.id,updates,MEM8(0x511e03),MEM8(0x511e00),MEM8(0x511e01),MEM32(world+0x4c),
            entity,entity?MEM16(entity+0x14)&32767:0);
    for(unsigned i=0;i<68;i++) fprintf(stderr,"%02x",MEM8(0x511e00+i));
    fprintf(stderr,"\n");
    /* The menu record and the equipment assigned to the live player
       are separate. Check both on real starts and on replay. */
    if(entity && MEM8(entity+0x16)==1) {
        uint32_t v=MEM32(entity+0xac);
        if(v) fprintf(stderr,"equipment visit=%u player=0 ids=%u,%u,%u\n",
                      visit.id,MEM8(v+0x90),MEM8(v+0x91),MEM8(v+0x92));
    }
    visit_snapshot("live");
    return 1;
}
static void visit_frame(unsigned submitted,unsigned phase,unsigned update,unsigned draw) {
    if(!visit.active || !visit.live) return;
    /* A tactical map samples input and draws while the world is frozen.
       Consume an update once, only on its own input sample. A deferred
       presentation can skip directly from a world step to a map draw. */
    int updated=visit.has_update && visit.update_sample==samples;
    visit.has_update=0;
    visit.frame_update_draw_us=updated?draw-update:0;
    if(!visit.visible){
        fprintf(stderr,"visit-frame id=%u tick=%u phase=%u ms=%u\n",
                visit.id,updates,phase,(Uint32)SDL_GetTicks()-start);
        visit.visible=1;
    }
    if(phase==4 && visit.last) {
        unsigned gap=submitted-visit.last;
        if(gap>visit.slowest) {
            visit.slowest=gap;
            visit.slow_update=updates-visit.first+1;
#ifdef FC_DESKTOP_PLAYER
            visit.slow_tape=writer.thread?tape_tick:0;
#endif
        }
        visit.intervals++;
        visit.elapsed_us+=gap;
        /* Draw starts before the HD pass. Submission precedes SDL output. */
        if(updated){
            visit.update_intervals++;
            visit.update_draw_us+=visit.frame_update_draw_us;
        }
        visit.draw_submit_us+=submitted-draw;
        visit.over33+=gap>33000;
        visit.over50+=gap>50000;
        visit.over100+=gap>100000;
    }
    visit.last=phase==4?submitted:0;
    visit.submitted++;
}
