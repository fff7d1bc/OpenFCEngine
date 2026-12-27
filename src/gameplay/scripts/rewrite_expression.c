/* The mission language has a shared eight-word operand stack. Programs
   can read variable banks through references, so keep each read live. */
#include "resources/game_stream.h"
#include "platform/records.h"
#include "core/play_session.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/missions/rewrite_spawns.h"
#include "gameplay/rewrite_session_layout.h"
#include "math/native_rng.h"
#include "native_expression.h"
#include "rewrite_expression.h"
#include "rewrite_messages.h"

enum {
    EMPTY_RESULT=0x4a3e34, STACK_BASE=0x4a3e38, INHIBIT=STACK_BASE+4*FC_EXPR_SLOTS,
    SIGNED_BYTES=0x511e60
};

static uint8_t code_byte(uint32_t p,int opcode) {
    (void)opcode;
    return fc_get_u8(p);
}
static uint32_t load(uint32_t p) { return fc_get_u32(p); }
static uint32_t operand(unsigned i) { return fc_get_u32(STACK_BASE+4*i); }
static uint32_t empty_result(void) { return fc_get_u32(EMPTY_RESULT); }
static void push(unsigned i,uint32_t value) { fc_set_u32(STACK_BASE+4*i,value); }

static uint32_t resolve(FcExprBank bank,uint32_t index,int indirect,unsigned op) {
    (void)op;
    uint32_t root=fc_get_u32(bank==EX_TIMER?PC_SCRIPT_TIMERS:bank==EX_USER?PC_SCRIPT_USERS:PC_SESSION);
    uint32_t p=root+4*index+(bank==EX_REFERENCE?PC_SESSION_REFERENCES:0);
    return indirect?fc_get_u32(p):p;
}
static void publish(const FcExpression *s,unsigned op,uint32_t p,uint32_t value) {
    (void)s;
    (void)op;
    fc_set_u32(p,value);
}
static uint32_t sample(uint32_t index,int single_byte) {
    if (single_byte) return fc_get_u8(SIGNED_BYTES+index);
    return fc_get_u32(fc_get_u32(PC_SCRIPT_SAMPLES)+4*index);
}

/* An unowned request has one argument. Only the two owned requests
   leave the admission result on the language's operand stack. */
static uint32_t invoke(const FcExpression *s,unsigned op) {
    switch (op) {
    case EX_RANDOM: return fc_random_primary();
    case EX_SPEECH: return fc_stream_append(s->right);
    case EX_PRIORITY: return fc_stream_first(s->right);
    case EX_SPEECH_OWNER: case EX_PRIORITY_OWNER:
        return fc_stream_request(s->right,s->owner,op==EX_PRIORITY_OWNER);
    case EX_QUERY:
        if (s->left) return fc_read_actor_attribute(s->left,s->right);
        return fc_actor_dispatch(load(s->owner+PC_ACTOR_METHOD),
                                 fc_actor_message(12,s->owner,s->right,0));
    case EX_MESSAGE:
        if (!s->target) fc_queue_actor_message(s->owner,s->left,s->right,1);
        else fc_notify_actor_list(FC_SELECT_NUMBER,s->target,s->left,s->right);
        break;
    case EX_MESSAGE_GROUP:
        fc_notify_actor_list(FC_SELECT_GROUP,s->target,s->left,s->right);
        break;
    case EX_MESSAGE_TEAM:
        fc_notify_actor_list(FC_SELECT_TEAM,s->target,s->left,s->right);
        break;
    case EX_SET_GRAPH_NODE_FLAG: fc_set_graph_node_flag(s->target,s->left,s->right); break;
    case EX_SPAWN_ID: fc_visit_spawns(FC_LOOKUP_ID,s->target,s->left,s->right); break;
    case EX_SPAWN_GROUP: fc_visit_spawns(FC_LOOKUP_GROUP,s->target,s->left,s->right); break;
    case EX_EDIT_PROP: fc_edit_prop(s->target,s->left,s->right); break;
    }
    /* Commands consume the three operands and produce no result. */
    return 0;
}

static uint32_t execute(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner) {
    if (!fc_get_u8(program)) return 1;
    if (fc_get_u8(INHIBIT)) return 0;
    push(0,1);
    if (initial<=INT32_MAX) push(1,initial);
    FcExpression state={
        .cursor=program,.depth=1+(initial<=INT32_MAX),.event=event,.owner=owner,
        .target=owner,.left=owner,.right=owner
    };
    static const FcExprHost host={
        .byte_at=code_byte,.operand=operand,.empty_result=empty_result,.push=push,
        .resolve=resolve,.read=load,.write=publish,.sample=sample,.invoke=invoke
    };
    fc_expression_run(&state,&host,EX_FETCH);
    return state.result;
}

uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_region_script(program,initial);
#endif
#ifdef FC_TEST_MISSION_SCRIPT
    fc_test_program(program,event,initial,owner,0);
#endif
    uint32_t result=execute(program,event,initial,owner);
#ifdef FC_TEST_MISSION_SCRIPT
    fc_test_program(program,event,initial,owner,1);
#endif
    return result;
}
