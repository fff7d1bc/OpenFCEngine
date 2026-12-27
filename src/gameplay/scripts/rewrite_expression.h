#ifndef FC_REWRITE_EXPRESSION_H
#define FC_REWRITE_EXPRESSION_H
#include <stdint.h>

/* A scheduled condition or action has no actor, event or initial operand.
   The rule cursor and elapsed time remain visible to script callbacks. */
typedef struct {
    uint32_t program,row,countdown_slot,elapsed;
} FcScheduledProgram;

uint32_t fc_run_scheduled_program(FcScheduledProgram call,uint32_t frame);
void fc_guest_mission_expression(void);
void fc_guest_resume_expression_fetch(void);
void fc_guest_resume_expression_negative(void);
void fc_guest_resume_expression_extended(void);
void fc_guest_resume_expression_short(void);
void fc_guest_resume_expression_word(void);
void fc_guest_resume_expression_event(void);
void fc_guest_resume_expression_jump(void);
void fc_guest_resume_expression_read_global(void);
void fc_guest_resume_expression_read_reference(void);
void fc_guest_resume_expression_read_timer(void);
void fc_guest_resume_expression_read_user(void);
void fc_guest_resume_expression_set_global(void);
void fc_guest_resume_expression_set_reference(void);
void fc_guest_resume_expression_set_timer(void);
void fc_guest_resume_expression_set_user(void);
void fc_guest_resume_expression_inc_global(void);
void fc_guest_resume_expression_inc_reference(void);
void fc_guest_resume_expression_inc_timer(void);
void fc_guest_resume_expression_inc_user(void);
void fc_guest_resume_expression_dec_global(void);
void fc_guest_resume_expression_dec_reference(void);
void fc_guest_resume_expression_dec_timer(void);
void fc_guest_resume_expression_dec_user(void);
void fc_guest_resume_expression_add_global(void);
void fc_guest_resume_expression_add_reference(void);
void fc_guest_resume_expression_add_timer(void);
void fc_guest_resume_expression_add_user(void);
void fc_guest_resume_expression_sub_global(void);
void fc_guest_resume_expression_sub_reference(void);
void fc_guest_resume_expression_sub_timer(void);
void fc_guest_resume_expression_sub_user(void);
void fc_guest_resume_expression_negate(void);
void fc_guest_resume_expression_signed_byte(void);
void fc_guest_resume_expression_random(void);
void fc_guest_resume_expression_priority_owner(void);
void fc_guest_resume_expression_speech_owner(void);
void fc_guest_resume_expression_priority(void);
void fc_guest_resume_expression_speech(void);
void fc_guest_resume_expression_branch(void);
void fc_guest_resume_expression_equal(void);
void fc_guest_resume_expression_unequal(void);
void fc_guest_resume_expression_greater(void);
void fc_guest_resume_expression_at_least(void);
void fc_guest_resume_expression_less(void);
void fc_guest_resume_expression_at_most(void);
void fc_guest_resume_expression_plus(void);
void fc_guest_resume_expression_minus(void);
void fc_guest_resume_expression_times(void);
void fc_guest_resume_expression_divide(void);
void fc_guest_resume_expression_modulo(void);
void fc_guest_resume_expression_both(void);
void fc_guest_resume_expression_either(void);
void fc_guest_resume_expression_finish(void);
void fc_guest_resume_expression_query(void);
void fc_guest_resume_expression_result(void);
void fc_guest_resume_expression_push(void);
void fc_guest_resume_expression_message(void);
void fc_guest_resume_expression_message_team(void);
void fc_guest_resume_expression_message_group(void);
void fc_guest_resume_expression_set_graph_node_flag(void);
void fc_guest_resume_expression_spawn_id(void);
void fc_guest_resume_expression_spawn_group(void);
void fc_guest_resume_expression_edit_prop(void);
void fc_guest_resume_expression_cleanup(void);
void fc_guest_resume_expression_next(void);

#endif
