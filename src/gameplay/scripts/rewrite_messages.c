/* Script messages use full selector and command words until publication.
   The inbox and delayed queue store a command byte and an argument byte. */
#include "core/play_session.h"
#include "actor_inbox.h"
#include "platform/records.h"
#include "rewrite_expression.h"
#include "rewrite_messages.h"

static uint8_t inbox_command(uint32_t actor,unsigned i) {
    return fc_get_u8(pc_inbox_slot(actor,i)+PC_MESSAGE_COMMAND);
}

static int defer_message(uint32_t actor,uint32_t command,uint32_t value) {
    FcRetryReservation reservation=fc_reserve_message(fc_get_u32(PC_RETRY_MASK));
    if (reservation.slot==FC_RETRY_SLOTS) return 0;
    uint32_t p=pc_retry_slot(reservation.slot);
    fc_set_u32(PC_RETRY_MASK,reservation.occupied);
    fc_set_u8(p+PC_MESSAGE_COMMAND,command);
    fc_set_u32(p+PC_RETRY_ACTOR,actor);
    fc_set_u8(p+PC_MESSAGE_ARGUMENT,value);
    uint32_t identity=fc_get_u32(actor+PC_ACTOR_ID);
    fc_set_u16(p+PC_RETRY_TIMER,FC_RETRY_PERIOD);
    fc_set_u32(p+PC_RETRY_ID,identity);
    return 1;
}

int fc_queue_actor_message(uint32_t actor,uint32_t command,uint32_t value,int defer) {
#ifdef FC_TEST_ACTOR_MESSAGE
    fc_test_message_attempt(actor,command,value,defer);
#endif
    FcMessagePolicy policy=fc_message_policy(fc_get_u8(actor+PC_ACTOR_CLASS));
    if (policy==FC_ACCEPT_SILENTLY) return 1;
    if (policy==FC_LIMIT_COMMANDS && !fc_message_allowed(command)) return 1;
    uint8_t first;
    unsigned slot=fc_first_vacancy(actor,inbox_command,&first);
    if (slot==FC_INBOX_SIZE) return defer && defer_message(actor,command,value);
    uint32_t p=pc_inbox_slot(actor,slot);
    fc_set_u8(p+PC_MESSAGE_COMMAND,command);
    fc_set_u8(p+PC_MESSAGE_ARGUMENT,value);
    return 1;
}

static uint16_t retry_timer(unsigned i) {
    return fc_get_u16(pc_retry_slot(i)+PC_RETRY_TIMER);
}
static void retry_set(unsigned i,uint16_t value,int renewed) {
    (void)renewed;
    fc_set_u16(pc_retry_slot(i)+PC_RETRY_TIMER,value);
}
static uint32_t retry_target(unsigned i) {
    return fc_get_u32(pc_retry_slot(i)+PC_RETRY_ACTOR);
}
static int retry_valid(unsigned i,uint32_t actor) {
    uint32_t identity=fc_get_u32(actor+PC_ACTOR_ID);
    return identity==fc_get_u32(pc_retry_slot(i)+PC_RETRY_ID);
}
static int retry_submit(void *ctx,unsigned i,uint32_t pending) {
    (void)ctx;
    (void)pending;
    uint32_t p=pc_retry_slot(i);
    uint32_t actor=retry_target(i);
    uint8_t value=fc_get_u8(p+PC_MESSAGE_ARGUMENT);
    return fc_queue_actor_message(actor,fc_get_u8(p+PC_MESSAGE_COMMAND),value,0);
}
static void retry_release(unsigned i,int delivered) {
    (void)delivered;
    fc_set_u32(PC_RETRY_MASK,fc_retire_message(fc_get_u32(PC_RETRY_MASK),i));
}

void fc_service_actor_messages(uint32_t elapsed) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_publish_input();
#endif
    const FcMessageQueue queue={NULL,retry_timer,retry_set,retry_target,retry_valid,retry_submit,retry_release};
    fc_service_messages(&queue,fc_get_u32(PC_RETRY_MASK),(uint16_t)elapsed);
}

typedef struct { uint32_t command,value; } Notification;

static uint32_t message_field(uint32_t actor,FcMessageSelector key) {
    if (key==FC_SELECT_NUMBER) return fc_get_u16(actor+PC_ACTOR_NUMBER);
    return fc_get_u8(actor+(key==FC_SELECT_GROUP?PC_ACTOR_GROUP:PC_ACTOR_TEAM));
}
static uint32_t message_identity(uint32_t actor) {
    return fc_get_u32(actor+PC_ACTOR_ID);
}
static uint32_t message_next(uint32_t actor) {
    return fc_get_u32(actor+PC_ACTOR_NEXT);
}
static void message_send(void *ctx,uint32_t actor,uint32_t identity) {
    (void)identity;
    const Notification *note=ctx;
    fc_queue_actor_message(actor,note->command,note->value,1);
}

void fc_notify_actor_list(FcMessageSelector selector,uint32_t key,uint32_t command,uint32_t value) {
#ifdef FC_DESKTOP_PLAYER
    if (selector==FC_SELECT_NUMBER) fc_session_signal(key,command,value);
#endif
    switch (fc_message_route(selector,command)) {
    case FC_SPECIAL_105: return;
    case FC_SPECIAL_124: fc_region_message(key,command,value); return;
    case FC_SPECIAL_126: fc_set_rule_uses(key,command,value); return;
    case FC_LIST: break;
    }
    Notification note={command,value};
    const FcMessageRoster list={&note,message_field,message_identity,message_next,message_send};
    fc_notify_actors(&list,fc_get_u32(PC_ACTOR_HEAD),selector,key);
}
