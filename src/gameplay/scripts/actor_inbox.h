#ifndef FC_ACTOR_INBOX_H
#define FC_ACTOR_INBOX_H
#include "platform/records.h"
#include "native_messages.h"
#include "rewrite_message_layout.h"

#ifdef FC_TEST_COMPACT
void fc_test_compact(uint32_t actor,unsigned index);
#endif

/* A command occupies two bytes. Move each pair in order. Only the
   command byte at the end of the inbox is cleared. */
static inline void fc_remove_message(uint32_t actor,unsigned index) {
#ifdef FC_TEST_COMPACT
    fc_test_compact(actor,index);
#endif
    for (unsigned i=index+1;i<FC_INBOX_SIZE;++i) {
        uint32_t source=pc_inbox_slot(actor,i);
        fc_set_u16(source-PC_MESSAGE_BYTES,fc_get_u16(source));
    }
    fc_set_u8(pc_inbox_slot(actor,FC_INBOX_SIZE-1),0);
}

/* Camera preset and platform direction each copy one argument byte.
   After removal the same slot can hold another matching command. */
static inline void fc_consume_byte_command(uint32_t actor,uint8_t command,uint32_t destination) {
    for (unsigned i=0;i<FC_INBOX_SIZE;) {
        uint32_t slot=pc_inbox_slot(actor,i);
        uint8_t code=fc_get_u8(slot+PC_MESSAGE_COMMAND);
        if (!code) break;
        uint8_t value=fc_get_u8(slot+PC_MESSAGE_ARGUMENT);
        if (code==command) {
            fc_set_u8(actor+destination,value);
            fc_remove_message(actor,i);
        } else ++i;
    }
}
#endif
