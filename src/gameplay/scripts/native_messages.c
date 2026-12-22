#include "native_messages.h"
#include "gameplay/actors/native_actor_selection.h"
#include "native_commands.h"

FcMessagePolicy fc_message_policy(uint8_t cls) {
    switch (cls) {
    case 2: case 3: case 4: case 7: case 15: case 23:return FC_ACCEPT_SILENTLY;
    case FC_CLASS_PLAYER_PROXY: case FC_CLASS_COMPOUND_PART:return FC_LIMIT_COMMANDS;
    default:return FC_USE_INBOX;
    }
}

int fc_message_allowed(uint32_t command) {
    /* Filters see the entire script word. Truncation belongs to storage. */
    return (command>=FC_CMD_DAMAGE && command<=FC_CMD_VISIBILITY) ||
           command==FC_CMD_REQUEST || command==FC_CMD_CANCEL;
}

unsigned fc_first_vacancy(uint32_t actor,uint8_t (*command_at)(uint32_t,unsigned),uint8_t *first) {
    /* The payload byte of a vacant slot is unspecified. A new request
     * may use a hole even if another request is waiting for its retry. */
    *first=command_at(actor,0);
    if (!*first) return 0;
    for (unsigned i=1;i<FC_INBOX_SIZE;i++)
        if (!command_at(actor,i)) return i;
    return FC_INBOX_SIZE;
}

FcRetryReservation fc_reserve_message(uint32_t occupied) {
    for (unsigned i=0;i<FC_RETRY_SLOTS;i++) {
        uint32_t bit=1u<<i;
        if (!(occupied&bit)) return (FcRetryReservation){i,occupied|bit};
    }
    return (FcRetryReservation){FC_RETRY_SLOTS,occupied};
}

uint32_t fc_retire_message(uint32_t live_mask,unsigned slot) {
    /* Retirement toggles the live bit after delivery. A callback can
       have published a different mask since the pass began. */
    return live_mask^(1u<<slot);
}

void fc_service_messages(const FcMessageQueue *queue,uint32_t pending,uint16_t elapsed) {
    /* Snapshot the physical order, then consult live records. Timer
     * subtraction wraps at 16 bits. A long step adds one period only. */
    for (unsigned i=0;pending && i<FC_RETRY_SLOTS;i++,pending>>=1) {
        if (!(pending&1)) continue;
        queue->set_timer(i,(uint16_t)(queue->timer(i)-elapsed),0);
        uint16_t left=queue->timer(i);
        if (left && left<=INT16_MAX) continue;
        uint32_t actor=queue->owner(i);
        queue->set_timer(i,(uint16_t)(queue->timer(i)+FC_RETRY_PERIOD),1);
        if (!queue->same_actor(i,actor)) queue->retire(i,0);
        else if (queue->retry(queue->context,i,pending)) queue->retire(i,1);
    }
}

FcMessageRoute fc_message_route(FcMessageSelector selector,uint32_t command) {
    if (selector==FC_SELECT_NUMBER) {
        switch (command) {
        case 105:return FC_SPECIAL_105;
        case 124:return FC_SPECIAL_124;
        case 126:return FC_SPECIAL_126;
        }
    }
    return FC_LIST;
}

void fc_notify_actors(const FcMessageRoster *list,uint32_t first,FcMessageSelector which,uint32_t value) {
    for (uint32_t actor=first;actor;actor=list->next(actor)) {
        if (list->field(actor,which)!=value) continue;
        uint32_t id=list->identity(actor);
        if (fc_roster_member(id)) list->send(list->context,actor,id);
    }
}
