/* A mission can count objectives in a retirement script (fc_guest_retireactor).
 * A separate scheduled condition checks the count and an action can set the
 * end delay. Both programs go through the expression interpreter below.
 * The mission supplies the programs, threshold and delay. See delayed_objective
 * in native_schedule_rules_test.c for an example using invented values. */
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "rewrite_schedule_layout.h"
#include "rewrite_schedule.h"
#include "rewrite_expression.h"

typedef struct {
    uint32_t sp,table,elapsed,count;
} ScheduleFrame;

static uint32_t word(uint32_t p) {
    uint32_t v=MEM32(p);
    return v;
}
static uint32_t size(void *ctx) {
    (void)ctx;
    return word(PC_RULE_COUNT);
}
static uint32_t slot(ScheduleFrame *f,uint32_t i,FcRuleField field) {
    return pc_rule_field(f->table,i,field);
}
static uint32_t read_rule(void *ctx,uint32_t i,FcRuleField field) {
    return word(slot(ctx,i,field));
}
static void write_rule(void *ctx,uint32_t i,FcRuleField field,uint32_t value) {
    uint32_t p=slot(ctx,i,field);
    MEM32(p)=value;
}
static uint32_t evaluate(ScheduleFrame *f,uint32_t row,uint32_t program) {
    FcScheduledProgram call={program,row,slot(f,row,FC_COUNTDOWN),f->elapsed};
    return fc_run_scheduled_program(call,f->sp-32);
}
static uint32_t predicate(void *ctx,uint32_t row,uint32_t program,uint32_t expired,uint32_t period) {
    (void)expired;
    /* Empty and inhibited programs leave both words for the next service. */
    g_ecx=period;
    g_edx=program;
    return evaluate(ctx,row,program);
}
static void action(void *ctx,uint32_t row,uint32_t program,uint32_t condition) {
    (void)condition;
    evaluate(ctx,row,program);
}

/* Capture the starting table once. The count stays live after every row.
   The table and expression writes can also reach the saved frame. */
static ScheduleFrame schedule_frame(uint32_t sp) {
    ScheduleFrame f={.sp=sp,.count=word(PC_RULE_COUNT)};
    MEM32(sp-4)=g_edi;
    if(f.count && f.count<=INT32_MAX) {
        f.table=word(PC_RULE_TABLE);
        MEM32(sp-8)=g_esi;
        MEM32(sp-12)=g_ebx;
    }
    return f;
}

static FcScheduleEnd update_rules(ScheduleFrame *f) {
    const FcMissionRules table={f,size,read_rule,write_rule,predicate,action};
    FcScheduleEnd end=fc_schedule_rules(&table,f->elapsed,f->count);
    if(end.visited) {
        g_ebx=MEM32(f->sp-12);
        g_esi=MEM32(f->sp-8);
    }
    g_edi=MEM32(f->sp-4);
    g_eax=end.limit;
    return end;
}

void fc_update_mission_schedule(uint32_t elapsed,uint32_t frame) {
    /* With no due program the next actor service still sees this delta. */
    g_edx=elapsed;
    ScheduleFrame f=schedule_frame(frame);
    f.elapsed=elapsed;
    update_rules(&f);
}

void fc_guest_mission_schedule(void) {
    ScheduleFrame f=schedule_frame(g_esp);
    if(f.count && f.count<=INT32_MAX) f.elapsed=MEM32(f.sp+4);
    FcScheduleEnd end=update_rules(&f);
    if(end.visited) {
        g_flag_k=FK_CMP; g_flag_a=end.visited; g_flag_b=end.limit; g_flag_cf=end.visited<end.limit;
    } else {
        g_flag_k=FK_TEST; g_flag_a=end.limit; g_flag_b=end.limit; g_flag_cf=0;
    }
    g_esp=f.sp+4;
}
