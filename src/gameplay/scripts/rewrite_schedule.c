/* A mission can count objectives in a retirement script (fc_guest_retireactor).
 * A separate scheduled condition checks the count and an action can set the
 * end delay. Both programs go through the expression interpreter below.
 * The mission supplies the programs, threshold and delay. See delayed_objective
 * in native_schedule_rules_test.c for an example using invented values. */
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "rewrite_schedule_layout.h"
#include "rewrite_schedule.h"

enum { TEST_SITE=0x436c1c, FIRE_SITE=0x436c32 };
typedef struct {
    uint32_t sp,table,elapsed;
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
static uint32_t evaluate(ScheduleFrame *f,uint32_t i,uint32_t site,uint32_t program) {
    uint32_t caller=g_cur_func;
    g_ebx=f->elapsed;
    g_edi=i;
    g_esi=slot(f,i,FC_COUNTDOWN);
    g_esp=f->sp-28;
    MEM32(g_esp+12)=0;
    MEM32(g_esp+8)=UINT32_MAX;
    MEM32(g_esp+4)=0;
    MEM32(g_esp)=program;
    (void)site;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    FC_ENTRY(fc_guest_mission_expression)();
    g_cur_func=caller;
    g_esp+=16;
    return g_eax;
}
static uint32_t predicate(void *ctx,uint32_t i,uint32_t program,uint32_t expired,uint32_t period) {
    g_eax=expired; g_ecx=period; g_edx=program;
    g_flag_k=FK_ADD; g_flag_a=expired; g_flag_b=period; g_flag_cf=(expired+period<expired);
    return evaluate(ctx,i,TEST_SITE,program);
}
static void action(void *ctx,uint32_t i,uint32_t program,uint32_t condition) {
    g_eax=program;
    g_flag_k=FK_TEST; g_flag_a=condition; g_flag_b=condition; g_flag_cf=0;
    evaluate(ctx,i,FIRE_SITE,program);
}

void fc_guest_mission_schedule(void) {
    uint32_t sp=g_esp;
    uint32_t count=word(PC_RULE_COUNT);
    MEM32(sp-4)=g_edi;
    if(count && count<=INT32_MAX) {
        ScheduleFrame f={sp,word(PC_RULE_TABLE),0};
        MEM32(sp-8)=g_esi;
        MEM32(sp-12)=g_ebx;
        f.elapsed=MEM32(sp+4);
        const FcMissionRules table={&f,size,read_rule,write_rule,predicate,action};
        FcScheduleEnd end=fc_schedule_rules(&table,f.elapsed,count);
        g_eax=end.limit;
        g_flag_k=FK_CMP; g_flag_a=end.visited; g_flag_b=end.limit; g_flag_cf=end.visited<end.limit;
        g_ebx=MEM32(sp-12); g_esi=MEM32(sp-8);
    } else {
        g_eax=count;
        g_flag_k=FK_TEST; g_flag_a=count; g_flag_b=count; g_flag_cf=0;
    }
    g_edi=MEM32(sp-4);
    g_esp=sp+4;
}
