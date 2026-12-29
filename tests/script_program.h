/* A real mission program with the selected caller's observers. */
#ifndef FC_TEST_SCRIPT_PROGRAM_H
#define FC_TEST_SCRIPT_PROGRAM_H
#include "script_queries.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "spawn_queries.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/rewrite_messages.h"
#include "math/native_rng.h"
#include "platform/records.h"
uint32_t fc_stream_append(uint32_t key);
uint32_t fc_stream_first(uint32_t key);
int fc_stream_request(uint32_t key,uint32_t actor,int force);
#include <stdlib.h>

static uint32_t script_speech(uint32_t key,uint32_t owner,int owned,int priority) {
    if (owned) return fc_stream_request(key,owner,priority);
    return priority?fc_stream_first(key):fc_stream_append(key);
}
static uint32_t script_query(uint32_t number,uint32_t owner,uint32_t field) {
    if (number) return fc_read_actor_attribute(number,field);
    return fc_actor_dispatch(fc_get_u32(owner+PC_ACTOR_METHOD),fc_actor_message(12,owner,field,0));
}
static void script_send(uint32_t kind,uint32_t key,uint32_t command,uint32_t value) {
    switch (kind) {
    case 0: fc_queue_actor_message(key,command,value,1); break;
    case 1: fc_notify_actor_list(FC_SELECT_NUMBER,key,command,value); break;
    case 2: fc_notify_actor_list(FC_SELECT_GROUP,key,command,value); break;
    case 3: fc_notify_actor_list(FC_SELECT_TEAM,key,command,value); break;
    case 4: fc_set_graph_node_flag(key,command,value); break;
    case 5: fc_visit_spawns(FC_LOOKUP_ID,key,command,value); break;
    case 6: fc_visit_spawns(FC_LOOKUP_GROUP,key,command,value); break;
    case 7: fc_edit_prop(key,command,value); break;
    default: abort();
    }
}

uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner) {
    static const FcScriptQueries hooks={fc_random_primary,script_speech,script_query,script_send};
#ifdef FC_TEST_MISSION_SCRIPT
    fc_test_program(program,event,initial,owner,0);
#endif
    uint32_t result=fc_test_program_run(program,event,initial,owner,&hooks);
#ifdef FC_TEST_MISSION_SCRIPT
    fc_test_program(program,event,initial,owner,1);
#endif
    return result;
}
#endif
