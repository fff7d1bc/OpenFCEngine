/* Exercise the replay stream using anonymous files and invented game data. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#define FC_TAPE_VALIDATE_ONLY 1
#include "replay/tape_io.h"
#include "replay/replay_library.c"
#include "replay_test_data.h"
#include "replay/replay_bookmarks.h"

static fc_replay_entry preview(FILE *f){
    assert(!fseek(f,0,SEEK_END));
    fc_replay_entry e={.size=ftell(f)};
    describe(f,&e);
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
static void check_copy(void){
    FILE *source=tmpfile(),*copy=tmpfile();
    assert(source && copy);
    fixture(source,0,1);
    fc_replay_entry e=preview(source);
    assert(e.status==FC_REPLAY_READY && e.ticks==2);
    assert(!strcmp(e.archive,"Mp") && e.mode==0 && e.level==8 && e.players==1);
    assert(e.slot==4 && e.custom && e.assisted && e.has_carry);
    assert(annotated_copy(source,copy,notes,5));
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
    assert(!annotated_copy(source,copy,notes,5));
    fclose(source);
    fclose(copy);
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
        assert(annotated_copy(source,copy,&bad,1)==(i==3));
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

int main(void){
    check_bookmarks();
    check_next_bookmark();
    check_copy();
    check_limits();
    check_late_error();
    puts("replay library OK");
    return 0;
}
