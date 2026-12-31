/* Exercise the replay stream using anonymous files and invented game data. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#define FC_TAPE_VALIDATE_ONLY 1
#include "replay/tape_io.h"
#include "library_check.h"
#include "replay_test_data.h"
#include "replay/replay_bookmarks.h"
void fc_watch_index_tick(fc_watch_timeline *t,unsigned tick,unsigned delta);
int fc_watch_index_end(fc_watch_timeline *t);

int fc_replay_dialog(const char *fields,unsigned tick,fc_camera_options out[2]);

static int fc_replay_validate(FILE *f){
    FcRecording plan;
    return fc_read_recording(f,&plan,0,NULL,NULL);
}

static fc_replay_entry preview(FILE *f){
    assert(!fseek(f,0,SEEK_END));
    fc_replay_entry e={.source.size=ftell(f)};
    fc_describe_replay(f,&e,0);
    return e;
}
static int inspect(FILE *file,fc_replay_details *details){
    fc_replay_entry entry=preview(file);
    assert(!fseek(file,12,SEEK_SET));
    int ok=fc_replay_inspect(file,&entry,details);
    assert(ftell(file)==12);
    return ok;
}

static void check_empty(const fc_replay_details *d){
    assert(!d->count && !d->total && !d->elapsed && !d->ticks);
    assert(!d->marks[1].text[0]);
}
static void check_pause(const fc_replay_details *d,unsigned tick,unsigned selected,
                        const char *note,unsigned next){
    fc_pause_bookmarks marks=fc_watch_bookmarks_at(d,tick,selected);
    assert(note?marks.note && !strcmp(marks.note,note):!marks.note);
    assert(marks.next_row==next);
}
static void check_next_bookmark(void){
    fc_replay_details d={.count=6,.marks={
        {.tick=2},{.tick=2,.text="FIRST"},{.tick=2,.text="SECOND"},
        {.tick=3},{.tick=3},{.tick=4,.text="LATER"}
    }};
    /* Seek to the first note on tick 2. Tick 3 has only plain marks,
       so stop on its first row even though tick 4 has a note. */
    check_pause(&d,1,0,NULL,2);
    check_pause(&d,2,2,"FIRST",4);
    check_pause(&d,2,0,"SECOND",4);
    check_pause(&d,3,0,NULL,6);
    /* A damaged note must not hide an earlier valid one. */
    d.marks[2].text[FC_REPLAY_NOTE_MAX]='!';
    check_pause(&d,2,0,"FIRST",4);
    /* A different future tick ends the search even in an unordered list. */
    d.marks[1].tick=3;
    check_pause(&d,1,0,NULL,1);
}
static void check_leave(int dialog){
    FILE *source=tmpfile();
    assert(source);
    fixture(source,0,0);
    rewind(source);
    replay_output out={.file=source};
    char row[REPLAY_LINE];
    while(fgets(row,sizeof row,source))++out.rows;
    assert(!fseek(source,0,SEEK_END));
    assert(put_record(&out,'T',"tick=3 clock=41 delta=24 a=65536 b=65536 other=9"));
    if(dialog)assert(put_record(&out,'D',"tick=3 action=leave"));
    assert(put_record(&out,'Z',"tick=3 reason=leave"));
    fc_replay_details d;
    assert(inspect(source,&d) && d.elapsed==41 && d.ticks==3);
    fc_watch_timeline t={.duration=d.elapsed,.ticks=d.ticks};
    tape_reader reader={0};
    assert(tape_scan(&reader,source,NULL,&t));
    for(unsigned i=0;i<=FC_WATCH_TRACK;i++){
        unsigned tick=i*41<=8000?1:i*41<=17000?2:3;
        assert(t.point[i].tick==tick);
        assert(t.point[i].elapsed==(tick==1?8:tick==2?17:41));
    }
    t=(fc_watch_timeline){.duration=d.elapsed+1,.ticks=d.ticks};
    reader=(tape_reader){0};
    assert(!tape_scan(&reader,source,NULL,&t));
    fclose(source);
}
static void check_timeline(void){
    /* Irregular deltas and two inputs at one clock. Take the first
       input at or after the requested instant, including the endpoints. */
    const unsigned delta[]={0,10,0,50,40};
    fc_watch_timeline t={.duration=100,.ticks=5};
    for(unsigned i=0;i<5;i++)fc_watch_index_tick(&t,i+1,delta[i]);
    assert(fc_watch_index_end(&t));
    assert(t.point[0].tick==1 && t.point[1].tick==2 && t.point[100].tick==2);
    assert(t.point[101].tick==4 && t.point[500].tick==4 && t.point[500].elapsed==60);
    assert(t.point[600].tick==4 && t.point[601].tick==5 && t.point[1000].tick==5);
    t=(fc_watch_timeline){.ticks=4};
    for(unsigned i=1;i<=4;i++)fc_watch_index_tick(&t,i,0);
    assert(fc_watch_index_end(&t) && t.point[0].tick==1 && t.point[501].tick==3);
    assert(t.point[1000].tick==4 && !t.point[1000].elapsed);
    t=(fc_watch_timeline){.duration=8431*8,.ticks=8431};
    for(unsigned i=1;i<=8431;i++)fc_watch_index_tick(&t,i,8);
    assert(fc_watch_index_end(&t) && t.point[992].tick==8364 && t.point[1000].tick==8431);
    /* A real scan ignores marks, seeds and dialog rows. Leave ends the
       session, even when the last input spans much of the recording. */
    check_leave(0);
    check_leave(1);
    puts("PASS timeline deltas, repeated clocks, endpoint on Leave and mismatched length");
}
static void check_rewind(void){
    fc_watch_history h={0};
    assert(!fc_watch_back(&h,1,0).tick);
    fc_watch_remember(&h,0,0);
    fc_watch_remember(&h,2,7);
    assert(!fc_watch_back(&h,2,7).tick);
    fc_watch_remember(&h,3,7);
    assert(h.latest==3 && h.previous==2 && h.count==1 && fc_watch_back(&h,3,7).tick==2);
    fc_watch_remember(&h,4,19);
    /* A step from 4 must wait through non-drawing inputs 5..8.
       A bookmark at 5 must never silently select picture 9. */
    assert(!fc_watch_picture_due(h.latest,5,0));
    fc_watch_remember(&h,9,47);
    fc_watch_remember(&h,9,47);
    assert(h.previous==4);
    assert(fc_watch_picture_due(h.latest,5,0));
    assert(!fc_watch_picture_due(h.latest,5,1));
    assert(fc_watch_picture_due(h.latest,9,1));
    assert(!fc_watch_picture_due(h.latest,0,0));
    assert(fc_watch_back(&h,9,47).tick==2);
    assert(fc_watch_back(&h,201,1518).tick==2);
    assert(fc_watch_back(&h,201,1519).tick==4);
    assert(fc_watch_back(&h,201,1547).tick==9);
    /* A large gap of non-drawing samples leaves one older picture. */
    fc_watch_remember(&h,300,3100);
    assert(fc_watch_back(&h,300,3100).tick==9);
    assert(fc_watch_back(&h,9,47).tick==2);
    /* Wrap the worst-case queue repeatedly, including duplicate unlocks. */
    for(unsigned i=1;i<=3*FC_WATCH_HISTORY;i++){
        fc_watch_remember(&h,300+i,3100+i);
        fc_watch_remember(&h,300+i,3100+i);
        assert(h.count<=FC_WATCH_HISTORY);
        assert(fc_watch_back(&h,300+i,3100+i).tick==(i<1500?9:300+i-1500));
        if(i>4500)assert(fc_watch_back(&h,300+i-3000,3100+i-3000).tick==300+i-4500);
    }
    assert(h.count==FC_WATCH_HISTORY);
    fc_replay_details d={.count=1,.total=1,.marks={{.tick=2,.text="ORIGINAL"}}};
    assert(fc_watch_pending(&d,notes,5));
    assert(d.count==6 && d.total==6);
    check_pause(&d,1,0,"THIRD",5);
    check_pause(&d,2,5,"ORIGINAL",0);
    check_pause(&d,2,6,"AT THE END!",0);
    d.total=d.count=FC_REPLAY_MARK_LIMIT-1;
    assert(!fc_watch_pending(&d,notes,2));
    assert(fc_watch_pending(&d,notes,1) && d.total==FC_REPLAY_MARK_LIMIT);
    assert(!fc_watch_pending(&d,notes,1));
    puts("PASS rewind timing, sparse and repeated pictures, previous edits and mark cap");
}
static void check_copy(void){
    FILE *source=tmpfile(),*copy=tmpfile();
    assert(source && copy);
    fixture(source,0,1);
    fc_replay_entry e=preview(source);
    assert(e.status==FC_REPLAY_READY && e.ticks==2);
    assert(!strcmp(e.archive,"Mp") && e.mode==0 && e.level==8 && e.players==1);
    assert(e.slot==4 && e.custom && e.assisted);
    FcRecording header;
    assert(fc_read_recording(source,&header,1,NULL,NULL) && header.has_carry);
    assert(fc_copy_replay_notes(source,copy,notes,5));
    fc_replay_details d={0};
    assert(inspect(copy,&d));
    check_details(&d);
    /* Tick zero shares the first frame. Play to Mark must still distinguish
       its note and the blank row inserted between the two new notes. */
    assert(!fc_watch_mark_tick(&d,0) && fc_watch_mark_tick(&d,2)==1);
    check_pause(&d,1,2,"BEGIN",7);
    check_pause(&d,1,5,NULL,7);
    check_pause(&d,1,0,"THIRD",7);
    check_pause(&d,2,0,"AT THE END!",0);
    fc_replay_entry changed=preview(copy);
    ++changed.ticks;
    assert(!fc_replay_inspect(copy,&changed,&d));
    check_empty(&d);
    rewind(source);
    rewind(copy);
    /* All original records must survive in order and with the same fields.
       Only canonical bookmark observations may have been inserted. */
    char before[REPLAY_LINE],after[REPLAY_LINE];
    unsigned added=0,tick=0;
    while(fgets(before,sizeof before,source)){
        char *payload=record_fields(before);
        for(;;){
            assert(fgets(after,sizeof after,copy));
            char *fields=record_fields(after);
            if(after[9]==before[9] && !strcmp(fields,payload))break;
            assert(strchr("TDAZ",before[9]) && after[9]=='E' &&
                   fc_replay_decode_bookmark(fields,tick,NULL)==1);
            ++added;
        }
        if(before[9]=='T')++tick;
    }
    assert(added==5 && fgetc(copy)==EOF);
    /* Damaged middle row still has plausible ends. Full selection must fail. */
    rewind(source);
    assert(fgets(before,sizeof before,source));
    assert(!fseek(source,0,SEEK_CUR));
    assert(fputc('!',source)!=EOF);
    assert(preview(source).status==FC_REPLAY_READY);
    assert(!fc_replay_validate(source));
    assert(!inspect(source,&d));
    check_empty(&d);
    assert(!fc_copy_replay_notes(source,copy,notes,5));
    fclose(source);
    fclose(copy);
}
static void check_note_lengths(void){
    FILE *source=tmpfile(),*copy=tmpfile();
    assert(source && copy);
    fixture(source,0,1);
    /* A note from the old player and a full new note must survive both
       the scan for playback and the browser's selection at the same tick. */
    fc_replay_mark edits[2]={{.tick=2},{.tick=2}};
    memset(edits[0].text,'A',100);
    memset(edits[1].text,'B',256);
    edits[1].text[255]='!';
    assert(fc_copy_replay_notes(source,copy,edits,2));
    assert(fc_replay_validate(copy));
    fc_replay_details d={0};
    assert(inspect(copy,&d) && d.count==4 && d.total==4);
    check_pause(&d,2,3,edits[0].text,0);
    check_pause(&d,2,4,edits[1].text,0);
    fclose(copy);
    fclose(source);

    char fields[640]="tick=2 kind=bookmark text=";
    for(unsigned i=0;i<257;i++)strcat(fields,"41");
    char decoded[FC_REPLAY_NOTE_MAX+1];
    assert(fc_replay_decode_bookmark(fields,2,decoded)==-1);
    assert(fc_replay_decode_bookmark(fields,2,NULL)==-1);
}
static void check_limits(void){
    FILE *source=tmpfile();
    assert(source);
    fixture(source,FC_REPLAY_MARK_LIMIT,1);
    fc_replay_details d={0};
    assert(inspect(source,&d) && d.total==FC_REPLAY_MARK_LIMIT+2 && d.count==FC_REPLAY_MARK_LIMIT);
    assert(d.ticks==2 && d.elapsed==17 && d.marks[0].elapsed==0);
    assert(d.marks[d.count-1].elapsed==8 && !d.marks[d.count-1].text[0]);
    check_pause(&d,1,0,"OLD",0);
    for(unsigned i=0;i<4;i++){
        fc_replay_mark bad={.tick=i==0?3:1};
        if(i==1)strcpy(bad.text,"NO\n");
        if(i==2)memset(bad.text,'A',sizeof bad.text);
        if(i==3)memset(bad.text,'Z',FC_REPLAY_NOTE_MAX);
        FILE *copy=tmpfile();
        assert(copy);
        assert(fc_copy_replay_notes(source,copy,&bad,1)==(i==3));
        if(i==3){
            assert(inspect(copy,&d) && d.total==FC_REPLAY_MARK_LIMIT+3);
        }
        fclose(copy);
    }
    fclose(source);
    source=tmpfile();
    assert(source);
    fixture(source,0,0);
    assert(preview(source).status==FC_REPLAY_INCOMPLETE);
    assert(!fc_replay_validate(source));
    assert(!inspect(source,&d));
    check_empty(&d);
    assert(!fseek(source,0,SEEK_END));
    assert(fputs("00000000 Z n=12 tick=2 reason=exit\n",source)>=0);
    assert(preview(source).status==FC_REPLAY_DAMAGED);
    fclose(source);
}

static void check_failed_load(void){
    /* A rejected map can reach the loader and record a seed, but never
       reach the first input. Keep the evidence out of the playable list. */
    FILE *attempt=tmpfile();
    assert(attempt);
    replay_output out=fixture_load(attempt);
    assert(put_record(&out,'Z',"tick=0 reason=load-failed"));
    fc_replay_entry e=preview(attempt);
    assert(e.status==FC_REPLAY_LOAD_FAILED && !e.ticks);
    fc_replay_details d;
    assert(!fc_replay_validate(attempt) && !inspect(attempt,&d));
    check_empty(&d);
    fclose(attempt);
}

static void check_late_error(void){
    /* A full display list cannot turn a later malformed observation into
       a valid recording. The row checksum and final tick are both valid. */
    FILE *source=tmpfile();
    assert(source);
    fixture(source,FC_REPLAY_MARK_LIMIT,0);
    rewind(source);
    replay_output out={.file=source};
    char row[REPLAY_LINE];
    while(fgets(row,sizeof row,source))++out.rows;
    assert(!fseek(source,0,SEEK_END));
    assert(put_record(&out,'E',"tick=2 kind=bookmark text=0a"));
    assert(put_record(&out,'Z',"tick=2 reason=leave"));
    assert(preview(source).status==FC_REPLAY_READY && !fc_replay_validate(source));
    fc_replay_details d;
    assert(!inspect(source,&d));
    check_empty(&d);
    fclose(source);
}

static void check_camera_inputs(void){
    fc_camera_options players[2]={{FC_CAMERA_REMEMBER,17,0,4},fc_camera_defaults()};
    char text[TAPE_CAMERA_DIGITS+1];
    tape_encode_cameras(text,players);
    assert(!strcmp(text,"07110004007f0100"));
    const char *bad[]={"0011010008000100","01000100007f0100","0711000400800100",
                       "00110100007f0200","07110004007f0107","07110004007F0100"};
    for(unsigned i=0;i<sizeof bad/sizeof *bad;i++){
        char row[128];
        snprintf(row,sizeof row,"tick=4 action=resume cameras=%s",bad[i]);
        assert(!fc_replay_dialog(row,4,players));
        assert(players[0].start==FC_CAMERA_REMEMBER && players[0].last==4);
    }
    assert(!fc_replay_dialog("tick=4 action=resume cameras=007f010007110004",5,players));
    assert(!fc_replay_dialog("tick=4 action=leave cameras=007f010007110004",4,players));
    assert(fc_replay_dialog("tick=4 action=resume cameras=007f010007110004",4,players));
    assert(players[0].allow_mission && players[0].cycle==FC_CAMERA_ALL);
    assert(players[1].start==FC_CAMERA_REMEMBER && fc_camera_start(players[1])==4);
}
int main(void){
    check_camera_inputs();
    check_bookmarks();
    check_next_bookmark();
    check_timeline();
    check_rewind();
    check_copy();
    check_note_lengths();
    check_limits();
    check_failed_load();
    check_late_error();
    puts("replay library OK");
    return 0;
}
