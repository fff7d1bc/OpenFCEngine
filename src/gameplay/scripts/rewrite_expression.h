#ifndef FC_REWRITE_EXPRESSION_H
#define FC_REWRITE_EXPRESSION_H
#include <stdint.h>
#include "native_expression.h"

/* All script calls share this stack. The stop flag is the byte just
   beyond the eighth word, including for callbacks during shutdown. */
enum {
    PC_EXPR_EMPTY=0x4a3e34, PC_EXPR_STACK=PC_EXPR_EMPTY+4,
    PC_EXPR_INHIBIT=PC_EXPR_STACK+4*FC_EXPR_SLOTS
};

void fc_initialize_scripts(void);
void fc_stop_scripts(void);
uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner);

/* Script destinations. Resolve live mission records at the time of use. */
void fc_region_message(uint32_t key,uint32_t command,uint32_t value);
void fc_set_rule_uses(uint32_t row,uint32_t command,uint32_t uses);
void fc_set_graph_node_flag(uint32_t graph,uint32_t close_node,uint32_t index);
void fc_edit_prop(uint32_t number,uint32_t command,uint32_t value);

#ifdef FC_TEST_MISSION_SCRIPT
void fc_test_program(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner,int complete);
#endif
#endif
