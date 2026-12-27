/* Mission timers and scheduled programs have different expiry rules. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "gameplay/scripts/native_expression.h"
#include "gameplay/scripts/native_schedule.h"
#include "gameplay/scripts/native_timer.h"

static void timers(void) {
    assert(FC_MISSION_TIMERS==32);
    const uint32_t elapsed[]={0,1,4,5,8,600,0x7fffffff,0x80000000,UINT32_MAX};
    const uint32_t bases[]={0,0x7fff0000,0x80000000,0xffff0000};
    for (unsigned b=0;b<sizeof bases/sizeof *bases;b++)
        for (unsigned i=0;i<sizeof elapsed/sizeof *elapsed;i++)
            for (unsigned n=0;n<=UINT16_MAX;n++) {
                uint32_t initial=bases[b]+n;
                FcTimerStep step=fc_advance_timer(initial,elapsed[i]);
                int live=(int32_t)initial>0;
                int32_t left=(int32_t)(initial-elapsed[i]);
                assert(step.store==live);
                assert(step.value==(live?(left<5?0:(uint32_t)left):initial));
            }
}

typedef struct {
    uint32_t value[FC_MISSION_TIMERS], writes;
    unsigned reads;
} Timers;

static uint32_t read_timer(void *context,unsigned slot) {
    Timers *t=context;
    assert(slot==t->reads && slot<FC_MISSION_TIMERS);
    ++t->reads;
    return t->value[slot];
}
static void write_timer(void *context,unsigned slot,uint32_t value) {
    Timers *t=context;
    assert(slot+1==t->reads && !(t->writes&(1u<<slot)));
    t->writes|=1u<<slot;
    t->value[slot]=value;
}
static void timer_bank(void) {
    Timers t={.value={0,1,UINT32_MAX,4,5,6,[30]=0x80000000u,[31]=INT32_MAX}};
    const FcTimerBank bank={&t,read_timer,write_timer};
    /* A zero step still expires short values and writes unchanged live slots. */
    assert(fc_advance_mission_timers(&bank,0)==INT32_MAX);
    assert(t.reads==32 && t.writes==0x8000003au);
    assert(!t.value[1] && !t.value[3] && t.value[4]==5 && t.value[5]==6);
    assert(t.value[2]==UINT32_MAX && t.value[30]==0x80000000u);
    t.reads=t.writes=0;
    assert(fc_advance_mission_timers(&bank,1)==INT32_MAX-1);
    assert(t.reads==32 && t.writes==0x80000030u);
    assert(!t.value[4] && t.value[5]==5 && t.value[31]==INT32_MAX-1);
    t.reads=t.writes=0;
    t.value[31]=UINT32_MAX;
    assert(fc_advance_mission_timers(&bank,UINT32_MAX)==UINT32_MAX);
    assert(t.reads==32 && t.writes==0x20 && t.value[5]==6);
}

typedef struct {
    uint32_t field[3][5], count;
    char log[64];
    unsigned index;
} Schedule;

static void note(Schedule *s,char action) {
    assert(s->index+1<sizeof s->log);
    s->log[s->index++]=action;
}
static uint32_t count(void *ctx) {
    Schedule *s=ctx;
    note(s,'#');
    return s->count;
}
static uint32_t read_rule(void *ctx,uint32_t row,FcRuleField field) {
    Schedule *s=ctx;
    assert(row<3);
    note(s,"uptca"[field]);
    return s->field[row][field];
}
static void write_rule(void *ctx,uint32_t row,FcRuleField field,uint32_t value) {
    Schedule *s=ctx;
    assert(row<3);
    note(s,"UPTCA"[field]);
    s->field[row][field]=value;
}
static uint32_t test_rule(void *ctx,uint32_t row,uint32_t program,uint32_t expired,uint32_t period) {
    Schedule *s=ctx;
    note(s,'?');
    assert(s->field[row][FC_COUNTDOWN]==expired+period);
    if (program==11) {
        assert(row==0 && expired==UINT32_MAX && period==0);
        s->field[row][FC_ACTION_PROGRAM]=33;
        s->count=2;
        return 0x80000000u;
    }
    if (program==22) {
        assert(row==1 && expired==0xfffffffeu && period==1);
        s->field[row][FC_COUNTDOWN]=21;
        return 0;
    }
    if (program==44) {
        s->count=0;
        s->field[row][FC_USES]=0;
    }
    return 1;
}
static void fire_rule(void *ctx,uint32_t row,uint32_t program,uint32_t result) {
    Schedule *s=ctx;
    note(s,'!');
    if (program==33) {
        assert(!row && result==0x80000000u);
        s->field[row][FC_USES]=4;
        s->field[1][FC_USES]=1;
    } else assert(program==55 && result==1);
}

static FcScheduleEnd run(Schedule *s,uint32_t elapsed) {
    FcMissionRules rules={s,count,read_rule,write_rule,test_rule,fire_rule};
    return fc_schedule_rules(&rules,elapsed,s->count);
}
static void programs(void) {
    /* New action chosen by the predicate, new uses and newly enabled
       row seen after the action. Period zero still gives two writes. */
    Schedule changed={.count=1,.field={{1,0,1,11,0},{0,1,0,22,0}}};
    FcScheduleEnd end=run(&changed,2);
    assert(end.visited==2 && end.limit==2);
    assert(!strcmp(changed.log,"utTpTc?a!uU#utTpTc?#"));
    assert(changed.field[0][FC_USES]==3 && changed.field[1][FC_USES]==1);
    assert(changed.field[1][FC_COUNTDOWN]==21);

    /* A predicate can end the pass but the current action still runs.
       Zero and negative uses are never decremented after the action. */
    Schedule shortened={.count=2,.field={{1,100,0,44,55}}};
    end=run(&shortened,1);
    assert(end.visited==1 && !end.limit);
    assert(!strcmp(shortened.log,"utTpTc?a!u#") && !shortened.field[0][FC_USES]);
    Schedule unlimited={.count=1,.field={{UINT32_MAX,3,1,1,55}}};
    run(&unlimited,8);
    assert(!strcmp(unlimited.log,"utTpTc?a!u#"));
    assert(unlimited.field[0][FC_COUNTDOWN]==0xfffffffcu);

    Schedule skipped={.count=3,.field={{0},{1,0,8},{1,0,0x80000000u}}};
    run(&skipped,8);
    assert(!strcmp(skipped.log,"u#utT#utT#"));
    assert(!skipped.field[1][FC_COUNTDOWN] && skipped.field[2][FC_COUNTDOWN]==0x7ffffff8);
    /* Expiry uses the sign bit of the wrapped difference. The previous
       case wrapped INT32_MIN - 8 to positive. Force the opposite crossing
       with a synthetic elapsed word outside the normal game range. */
    Schedule wrapped={.count=1,.field={{1,2,INT32_MAX,1,55}}};
    run(&wrapped,UINT32_MAX);
    assert(!strcmp(wrapped.log,"utTpTc?a!uU#"));
    assert(wrapped.field[0][FC_COUNTDOWN]==0x80000002u);
    Schedule none={.count=UINT32_MAX};
    end=run(&none,1);
    assert(!end.visited && end.limit==UINT32_MAX && !none.index);
}

/* Why can a mission keep running after its third objective?
   An invented event counts it, but a separate rule must come due and
   start an end delay. These programs, slots and times are test data. */
enum { EVENT, CONDITION, ACTION };
#define LITERAL(n) (0x80u + (n))
static const uint8_t script[][8]={
    [EVENT]     = { LITERAL(7), EX_INC_USER, 0 },
    [CONDITION] = { LITERAL(7), EX_READ_USER, LITERAL(2), EX_GREATER, 0 },
    [ACTION]    = { LITERAL(1), LITERAL(11), EX_SET_GLOBAL,
                    LITERAL(19), LITERAL(1), EX_SET_REFERENCE, 0 }
};

enum { OBJECTIVES, RESULT, DELAY };
static uint32_t values[3], operands[FC_EXPR_SLOTS], current;
static unsigned checks, fires, writes;

static uint8_t byte_at(uint32_t offset,int opcode) {
    (void)opcode;
    assert(offset<sizeof script[0]);
    return script[current][offset];
}
static uint32_t operand(unsigned i) { return operands[i]; }
static void push(unsigned i,uint32_t value) { operands[i]=value; }
static void decoded(const FcExpression *s,unsigned op) { (void)s; (void)op; }
static void intermediate(unsigned op,uint32_t value) { (void)op; (void)value; }

static uint32_t resolve(FcExprBank bank,uint32_t index,int indirect,unsigned op) {
    (void)op;
    if (bank==EX_USER && index==7 && !indirect) return OBJECTIVES;
    if (bank==EX_GLOBAL && index==11 && !indirect) return RESULT;
    assert(bank==EX_REFERENCE && index==1 && indirect);
    return DELAY;
}
static uint32_t read_value(uint32_t slot) { return values[slot]; }
static void write_value(const FcExpression *s,unsigned op,uint32_t slot,uint32_t value) {
    (void)s;
    if (current==EVENT) {
        assert(op==EX_INC_USER && slot==OBJECTIVES);
    } else {
        assert(current==ACTION && writes<2);
        if (!writes) assert(op==EX_SET_GLOBAL && slot==RESULT && value==1);
        else assert(op==EX_SET_REFERENCE && slot==DELAY && value==19);
        ++writes;
    }
    values[slot]=value;
}
static uint32_t evaluate(uint32_t program) {
    static const FcExprHost host={
        .byte_at=byte_at, .operand=operand, .push=push, .decoded=decoded,
        .resolve=resolve, .read=read_value, .write=write_value, .intermediate=intermediate
    };
    assert(program<=ACTION);
    current=program;
    operands[0]=1;
    FcExpression expr={.depth=1};
    FcExprExit status=fc_expression_run(&expr,&host,EX_FETCH);
    assert(status==EX_NORMAL);
    return expr.result;
}
static uint32_t test_objective(void *ctx,uint32_t row,uint32_t program,uint32_t expired,uint32_t period) {
    Schedule *s=ctx;
    assert(row==0 && program==CONDITION);
    assert(expired==UINT32_MAX && period==4 && s->field[0][FC_COUNTDOWN]==3);
    ++checks;
    return evaluate(program);
}
static void fire_objective(void *ctx,uint32_t row,uint32_t program,uint32_t result) {
    Schedule *s=ctx;
    assert(row==0 && program==ACTION && result==1 && s->field[0][FC_USES]==1);
    ++fires;
    evaluate(program);
}
static void step(Schedule *s,uint32_t elapsed,uint32_t timer,unsigned tests,unsigned actions) {
    FcMissionRules rules={s,count,read_rule,write_rule,test_objective,fire_objective};
    FcScheduleEnd end=fc_schedule_rules(&rules,elapsed,s->count);
    assert(end.visited==1 && end.limit==1 && s->field[0][FC_COUNTDOWN]==timer);
    assert(checks==tests && fires==actions);
    assert(s->field[0][FC_USES]==1-fires && writes==fires*2);
    assert(values[RESULT]==fires && values[DELAY]==fires*19);
    printf("%u objectives, elapsed %u -> timer %u, checks %u, actions %u\n",
           (unsigned)values[OBJECTIVES],(unsigned)elapsed,
           (unsigned)s->field[0][FC_COUNTDOWN],checks,fires);
}
static void delayed_objective(void) {
    Schedule s={.count=1,.field={{1,4,1,CONDITION,ACTION}}};
    evaluate(EVENT);
    evaluate(EVENT);
    assert(values[OBJECTIVES]==2);
    step(&s,2,3,1,0); /* 1 - 2 = -1. Reload to 3, then 2 > 2 fails. */
    evaluate(EVENT);
    assert(values[OBJECTIVES]==3);
    step(&s,3,0,1,0); /* 3 - 3 = 0. No condition check yet. */
    step(&s,1,3,2,1); /* 0 - 1 = -1. Now 3 > 2 passes. */
    step(&s,4,3,2,1); /* Single use spent. The rule stays idle. */
}

static void first_intervals(void) {
    FcRuleStart negative=fc_rule_start(UINT32_MAX);
    assert(!negative.take_draw && negative.scaled==0xfffffffbu && negative.period==5);
    FcRuleStart zero=fc_rule_start(0);
    assert(zero.take_draw && zero.period==0);
    FcRuleStart positive=fc_rule_start(1);
    assert(positive.take_draw && positive.period==5);
    /* Sign changes after scaling. The most negative value is its own
       magnitude in a 32-bit word. */
    FcRuleStart wrapped=fc_rule_start(0x20000000u);
    assert(!wrapped.take_draw && wrapped.scaled==0xa0000000u && wrapped.period==0x60000000u);
    assert(fc_rule_start(0x80000000u).period==0x80000000u);
    assert(fc_rule_start(0xa0000000u).take_draw);
}

int main(void) {
    first_intervals();
    timers();
    timer_bank();
    programs();
    delayed_objective();
    return 0;
}
