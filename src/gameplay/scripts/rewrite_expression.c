/* Bridge the game-specific stack, four variable banks, command callbacks
 * and live continuation state to the portable mission language. */
#include "core/play_session.h"
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "native_expression.h"
#include "rewrite_expression.h"
#include "gameplay/rewrite_session_layout.h"

enum {
    EMPTY_RESULT=0x4a3e34, STACK_BASE=0x4a3e38, INHIBIT=STACK_BASE+4*FC_EXPR_SLOTS,
    SIGNED_BYTES=0x511e60,
    DEPTH_WORD=20, EVENT_WORD=24, NEXT_WORD=28, OWNER_WORD=32
};

static uint8_t code_byte(uint32_t p,int opcode) {
    uint8_t value=MEM8(p);
    (void)opcode;
    return value;
}
static uint32_t load(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
static uint32_t byte_value(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static void store(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}

static void test_bits(uint32_t v) {
    g_flag_k=FK_TEST; g_flag_a=v; g_flag_b=v; g_flag_cf=0;
}
static uint32_t slot(unsigned i) {return STACK_BASE+4*i;}
static uint32_t operand(unsigned i) {return load(slot(i));}
static uint32_t empty_result(void) {return load(EMPTY_RESULT);}
static void balance(unsigned depth) {
    MEM32(g_esp+DEPTH_WORD)=depth;
    MEM32(g_esp+NEXT_WORD)=slot(depth);
}
static void push(unsigned i,uint32_t value) {
    store(slot(i),value);
    balance(i+1);
}

/* In a three-argument operation the last pop leaves the previous depth
 * in DX. The table read is only needed when testing the original access
 * stream. Live scripts are dispatched directly by the portable engine. */
static void decoded(const FcExpression *s,unsigned op) {
    g_ecx=slot(s->depth);
    if (op>=128) return;
    if (op>=EX_NEGATE) {
        balance(s->depth);
        g_edx=s->depth+(op>=EX_FIRST_COMMAND);
    }
    g_eax=op-1;
    g_flag_a=g_eax; g_flag_b=EX_LAST_COMMAND-1;
    g_flag_k=FK_CMP; g_flag_cf=g_eax<g_flag_b;
}

static uint32_t resolve(FcExprBank bank,uint32_t index,int indirect,unsigned op) {
    /* fc_guest_mission_bind writes the reference table inside the session.
       EX_SET_REFERENCE follows a slot, so an assignment through slot 2
       reaches the countdown consumed by vl_advance_mission_countdown. */
    uint32_t root=load(bank==EX_TIMER?PC_SCRIPT_TIMERS:bank==EX_USER?PC_SCRIPT_USERS:PC_SESSION);
    if (indirect || op==EX_SET_TIMER) g_ecx=root;
    uint32_t p=root+4*index+(bank==EX_REFERENCE?PC_SESSION_REFERENCES:0);
    return indirect?load(p):p;
}
static void publish(const FcExpression *s,unsigned op,uint32_t p,uint32_t value) {
    if (op==EX_ADD_TIMER) g_ecx=s->left*5;
    if (op==EX_SUB_TIMER) g_ecx=value;
    store(p,value);
}
static uint32_t sample(uint32_t index,int single_byte) {
    if (single_byte) return byte_value(SIGNED_BYTES+index);
    g_ecx=load(PC_SCRIPT_SAMPLES);
    return load(g_ecx+4*index);
}

/* Some operations leave an auxiliary result in CX even on the last
 * instruction. Subsequent opcodes reload the current stack cursor. */
static void intermediate(unsigned op,uint32_t value) {
    switch (op) {
    case EX_EXTENDED: case EX_WORD: g_ecx=value&255; break;
    case EX_RANDOM: g_ecx=0u-(value>>31); break;
    case EX_READ_TIMER: g_ecx=value>>31; break;
    case EX_BRANCH: case EX_GREATER: case EX_AT_MOST: g_ecx=value; break;
    }
}

static uint32_t dispatch(uint32_t site,recomp_func_t fn,unsigned argc,
                         uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    (void)site;
    uint32_t parent=g_cur_func;
    uint32_t args[]={a,b,c,d};
    for (unsigned i=argc;i>0;i--) {
        g_esp-=4;
        MEM32(g_esp)=args[i-1];
    }
    if (!fn) {
        uint32_t target=load(g_eax+4);
        fn=RECOMP_RESOLVE_SITE(target);
    }
    if (fn) {
        g_esp-=4;
        MEM32(g_esp)=RECOMP_RETADDR;
        fn();
        g_cur_func=parent;
    } else g_eax=0;
    g_esp+=4*argc;
    return g_eax;
}

static uint32_t invoke(const FcExpression *s,unsigned op) {
    g_ebx=s->cursor;
    g_ebp=s->target;
    g_edi=s->left;
    g_esi=s->right;
    switch (op) {
    case EX_RANDOM:
        test_bits(s->right);
        return dispatch(0x457844,FC_ENTRY(fc_guest_rng_draw_primary),0,0,0,0,0);
    case EX_SPEECH:
        /* The mission passes an unowned stream ID. Stock PA scripts for
           capture event 6 check a cooldown and clear global 56. A draw
           modulo 5 gates the request. Another modulo 3 picks 50, 51 or
           52, even the previous line. After this call the script sets
           its cooldown even if a full queue dropped the request. */
        return dispatch(0x457898,FC_ENTRY(fc_guest_streamappend),1,s->right,0,0,0);
    case EX_PRIORITY:
        return dispatch(0x45788a,FC_ENTRY(fc_guest_streamfirst),1,s->right,0,0,0);
    case EX_PRIORITY_OWNER:
        g_edx=s->owner;
        return dispatch(0x457867,FC_ENTRY(fc_guest_streamrequest),3,s->right,s->owner,1,0);
    case EX_SPEECH_OWNER:
        g_eax=s->owner;
        return dispatch(0x45787c,FC_ENTRY(fc_guest_streamrequest),3,s->right,s->owner,0,0);
    case EX_QUERY:
        test_bits(s->left);
        if (s->left) return dispatch(0x45796d,FC_ENTRY(fc_guest_findactor),2,s->left,s->right,0,0);
        g_eax=s->owner;
        return dispatch(0x457963,NULL,4,12,s->owner,s->right,0);
    case EX_MESSAGE:
        test_bits(s->target);
        if (!s->target) {
            g_ecx=s->owner;
            return dispatch(0x45799c,FC_ENTRY(fc_guest_message_admit),4,s->owner,s->left,s->right,1);
        }
        break;
    }
    /* Full words are observable at the boundary, even when the recipient
     * only consumes a byte. Preserve selector, command and payload order. */
    static const struct {uint32_t site;recomp_func_t fn;} commands[]={
        [EX_MESSAGE-EX_FIRST_COMMAND]             ={0x4579a9,FC_ENTRY(fc_guest_message_number)},
        [EX_MESSAGE_GROUP-EX_FIRST_COMMAND]       ={0x4579bd,FC_ENTRY(fc_guest_message_group)},
        [EX_MESSAGE_TEAM-EX_FIRST_COMMAND]        ={0x4579b3,FC_ENTRY(fc_guest_message_team)},
        [EX_SET_GRAPH_NODE_FLAG-EX_FIRST_COMMAND] ={0x4579c7,FC_ENTRY(fc_guest_set_graph_node_flag)},
        [EX_SPAWN_ID-EX_FIRST_COMMAND]            ={0x4579d1,FC_ENTRY(fc_guest_spawn_id)},
        [EX_SPAWN_GROUP-EX_FIRST_COMMAND]         ={0x4579db,FC_ENTRY(fc_guest_spawn_group)},
        [EX_EDIT_PROP-EX_FIRST_COMMAND]           ={0x4579e5,FC_ENTRY(fc_guest_editprop)}
    };
    unsigned i=op-EX_FIRST_COMMAND;
    return dispatch(commands[i].site,commands[i].fn,3,s->target,s->left,s->right,0);
}

static const FcExprHost host={
    code_byte,operand,empty_result,push,decoded,resolve,load,publish,sample,invoke,intermediate
};

static void save_frame(uint32_t frame,uint32_t bx,uint32_t si,uint32_t di) {
    MEM32(frame-4)=bx;
    MEM32(frame-8)=g_ebp;
    MEM32(frame-12)=si;
    MEM32(frame-16)=di;
    g_esp=frame-16;
}
static void complete(void) {
    g_edi=MEM32(g_esp);
    g_esi=MEM32(g_esp+4);
    g_ebp=MEM32(g_esp+8);
    g_ebx=MEM32(g_esp+12);
    g_esp+=20;
}
static uint32_t run_expression(FcExpression *state,unsigned op) {
    FcExprExit status=fc_expression_run(state,&host,op);
    test_bits(0);
    if (status==EX_NORMAL) {
        g_edx=state->depth;
        g_flag_k=FK_NARROW(FK_CMP,24);
    }
    return state->result;
}

static uint32_t start_expression(uint32_t program) {
    if (!code_byte(program,0)) {
        test_bits(0);
        g_flag_k=FK_NARROW(FK_TEST,24);
        return 1;
    }
    if (byte_value(INHIBIT)) {
        test_bits(0);
        return 0;
    }
    uint32_t initial=MEM32(g_esp+NEXT_WORD);
    store(slot(0),1);
    if (initial<=INT32_MAX) store(slot(1),initial);
    unsigned depth=1+(initial<=INT32_MAX);
    balance(depth);
    /* A shared operand slot can reach the argument words. Read these
       after seeding the stack, including for a scheduled program. */
    uint32_t owner=MEM32(g_esp+OWNER_WORD);
    FcExpression state={
        .cursor=program,.depth=depth,.event=MEM32(g_esp+EVENT_WORD),.owner=owner,
        .target=owner,.left=owner,.right=owner
    };
    return run_expression(&state,EX_FETCH);
}

uint32_t fc_run_scheduled_program(FcScheduledProgram call,uint32_t frame) {
    /* The VM reuses the first and third words for depth and cursor.
       Preserve their initial values even on an empty or inhibited script. */
    MEM32(frame+16)=0;
    MEM32(frame+12)=UINT32_MAX;
    MEM32(frame+8)=0;
    MEM32(frame+4)=call.program;
    MEM32(frame)=RECOMP_RETADDR;
#ifdef FC_DESKTOP_PLAYER
    fc_session_region_script(call.program,UINT32_MAX);
#endif
    uint32_t parent=g_esp;
    save_frame(frame,call.elapsed,call.countdown_slot,call.row);
    uint32_t result=start_expression(call.program);
    /* Only the saved frame pointer survives into the next rule. The
       scheduler restores its own remaining saved words after the pass. */
    g_ebp=MEM32(g_esp+8);
    g_esp=parent;
    return result;
}

void fc_guest_mission_expression(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_region_script(MEM32(g_esp+4),MEM32(g_esp+12));
#endif
    save_frame(g_esp,g_ebx,g_esi,g_edi);
    g_eax=start_expression(MEM32(g_esp+DEPTH_WORD));
    complete();
}

/* A continuation has already consumed its operands. Only these entries
   recover the live cursor and partially decoded values from registers. */
static void resume(unsigned op) {
    FcExpression state={
        .cursor=g_ebx,.depth=MEM32(g_esp+DEPTH_WORD),
        .event=MEM32(g_esp+EVENT_WORD),.owner=MEM32(g_esp+OWNER_WORD),
        .target=g_ebp,.left=g_edi,.right=g_esi
    };
    g_eax=run_expression(&state,op);
    complete();
}

void fc_guest_resume_expression_fetch(void) {resume(EX_FETCH);}
void fc_guest_resume_expression_negative(void) {resume(EX_NEGATIVE);}
void fc_guest_resume_expression_extended(void) {resume(EX_EXTENDED);}
void fc_guest_resume_expression_short(void) {resume(EX_SHORT);}
void fc_guest_resume_expression_word(void) {resume(EX_WORD);}
void fc_guest_resume_expression_event(void) {resume(EX_EVENT);}
void fc_guest_resume_expression_jump(void) {resume(EX_JUMP);}
void fc_guest_resume_expression_read_global(void) {resume(EX_READ_GLOBAL);}
void fc_guest_resume_expression_read_reference(void) {resume(EX_READ_REFERENCE);}
void fc_guest_resume_expression_read_timer(void) {resume(EX_READ_TIMER);}
void fc_guest_resume_expression_read_user(void) {resume(EX_READ_USER);}
void fc_guest_resume_expression_set_global(void) {resume(EX_SET_GLOBAL);}
void fc_guest_resume_expression_set_reference(void) {resume(EX_SET_REFERENCE);}
void fc_guest_resume_expression_set_timer(void) {resume(EX_SET_TIMER);}
void fc_guest_resume_expression_set_user(void) {resume(EX_SET_USER);}
void fc_guest_resume_expression_inc_global(void) {resume(EX_INC_GLOBAL);}
void fc_guest_resume_expression_inc_reference(void) {resume(EX_INC_REFERENCE);}
void fc_guest_resume_expression_inc_timer(void) {resume(EX_INC_TIMER);}
void fc_guest_resume_expression_inc_user(void) {resume(EX_INC_USER);}
void fc_guest_resume_expression_dec_global(void) {resume(EX_DEC_GLOBAL);}
void fc_guest_resume_expression_dec_reference(void) {resume(EX_DEC_REFERENCE);}
void fc_guest_resume_expression_dec_timer(void) {resume(EX_DEC_TIMER);}
void fc_guest_resume_expression_dec_user(void) {resume(EX_DEC_USER);}
void fc_guest_resume_expression_add_global(void) {resume(EX_ADD_GLOBAL);}
void fc_guest_resume_expression_add_reference(void) {resume(EX_ADD_REFERENCE);}
void fc_guest_resume_expression_add_timer(void) {resume(EX_ADD_TIMER);}
void fc_guest_resume_expression_add_user(void) {resume(EX_ADD_USER);}
void fc_guest_resume_expression_sub_global(void) {resume(EX_SUB_GLOBAL);}
void fc_guest_resume_expression_sub_reference(void) {resume(EX_SUB_REFERENCE);}
void fc_guest_resume_expression_sub_timer(void) {resume(EX_SUB_TIMER);}
void fc_guest_resume_expression_sub_user(void) {resume(EX_SUB_USER);}
void fc_guest_resume_expression_negate(void) {resume(EX_NEGATE);}
void fc_guest_resume_expression_signed_byte(void) {resume(EX_SIGNED_BYTE);}
void fc_guest_resume_expression_random(void) {resume(EX_RANDOM);}
void fc_guest_resume_expression_priority_owner(void) {resume(EX_PRIORITY_OWNER);}
void fc_guest_resume_expression_speech_owner(void) {resume(EX_SPEECH_OWNER);}
void fc_guest_resume_expression_priority(void) {resume(EX_PRIORITY);}
void fc_guest_resume_expression_speech(void) {resume(EX_SPEECH);}
void fc_guest_resume_expression_branch(void) {resume(EX_BRANCH);}
void fc_guest_resume_expression_equal(void) {resume(EX_EQUAL);}
void fc_guest_resume_expression_unequal(void) {resume(EX_UNEQUAL);}
void fc_guest_resume_expression_greater(void) {resume(EX_GREATER);}
void fc_guest_resume_expression_at_least(void) {resume(EX_AT_LEAST);}
void fc_guest_resume_expression_less(void) {resume(EX_LESS);}
void fc_guest_resume_expression_at_most(void) {resume(EX_AT_MOST);}
void fc_guest_resume_expression_plus(void) {resume(EX_PLUS);}
void fc_guest_resume_expression_minus(void) {resume(EX_MINUS);}
void fc_guest_resume_expression_times(void) {resume(EX_TIMES);}
void fc_guest_resume_expression_divide(void) {resume(EX_DIVIDE);}
void fc_guest_resume_expression_modulo(void) {resume(EX_MODULO);}
void fc_guest_resume_expression_both(void) {resume(EX_BOTH);}
void fc_guest_resume_expression_either(void) {resume(EX_EITHER);}
void fc_guest_resume_expression_finish(void) {resume(EX_FINISH);}
void fc_guest_resume_expression_query(void) {resume(EX_QUERY);}
void fc_guest_resume_expression_result(void) {g_esi=g_eax;resume(EX_PUSH);}
void fc_guest_resume_expression_push(void) {resume(EX_PUSH);}
void fc_guest_resume_expression_message(void) {resume(EX_MESSAGE);}
void fc_guest_resume_expression_message_team(void) {resume(EX_MESSAGE_TEAM);}
void fc_guest_resume_expression_message_group(void) {resume(EX_MESSAGE_GROUP);}
void fc_guest_resume_expression_set_graph_node_flag(void) {resume(EX_SET_GRAPH_NODE_FLAG);}
void fc_guest_resume_expression_spawn_id(void) {resume(EX_SPAWN_ID);}
void fc_guest_resume_expression_spawn_group(void) {resume(EX_SPAWN_GROUP);}
void fc_guest_resume_expression_edit_prop(void) {resume(EX_EDIT_PROP);}
void fc_guest_resume_expression_cleanup(void) {g_esp+=12;resume(EX_NEXT);}
void fc_guest_resume_expression_next(void) {resume(EX_NEXT);}
