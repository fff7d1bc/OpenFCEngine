#ifndef FC_REWRITE_MESSAGES_H
#define FC_REWRITE_MESSAGES_H
#include "native_messages.h"

int fc_queue_actor_message(uint32_t actor,uint32_t command,uint32_t value,int defer);
void fc_notify_actor_list(FcMessageSelector selector,uint32_t key,uint32_t command,uint32_t value);
void fc_service_actor_messages(uint32_t elapsed);
void fc_process_actor_commands(void);

#ifdef FC_TEST_ACTOR_MESSAGE
void fc_test_message_attempt(uint32_t actor,uint32_t command,uint32_t value,int defer);
#endif
#endif
