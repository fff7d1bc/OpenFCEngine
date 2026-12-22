/* Actor inbox policy, deferred delivery and roster selection. The engine
 * supplies a live view so a callback can change later observations. */
#ifndef FC_NATIVE_MESSAGES_H
#define FC_NATIVE_MESSAGES_H
#include <stdint.h>

enum { FC_INBOX_SIZE=4, FC_RETRY_PERIOD=600, FC_RETRY_SLOTS=16 };
typedef enum { FC_ACCEPT_SILENTLY, FC_LIMIT_COMMANDS, FC_USE_INBOX } FcMessagePolicy;
/* Match a 16-bit actor number or an 8-bit group or team. A separate
   32-bit identity tells the sender whether that actor is still live. */
typedef enum { FC_SELECT_NUMBER, FC_SELECT_GROUP, FC_SELECT_TEAM } FcMessageSelector;
typedef enum { FC_LIST, FC_SPECIAL_105, FC_SPECIAL_124, FC_SPECIAL_126 } FcMessageRoute;

FcMessagePolicy fc_message_policy(uint8_t actor_class);
int fc_message_allowed(uint32_t command);
unsigned fc_first_vacancy(uint32_t actor,uint8_t (*command_at)(uint32_t,unsigned),uint8_t *first);

typedef struct {
    unsigned slot;       /* FC_RETRY_SLOTS if no space */
    uint32_t occupied;
} FcRetryReservation;
FcRetryReservation fc_reserve_message(uint32_t occupied);
uint32_t fc_retire_message(uint32_t live_mask,unsigned slot);

typedef struct {
    void *context;
    uint16_t (*timer)(unsigned i);
    void (*set_timer)(unsigned i,uint16_t value,int renewed);
    uint32_t (*owner)(unsigned i);
    int (*same_actor)(unsigned i,uint32_t owner);
    int (*retry)(void *ctx,unsigned i,uint32_t pending);
    void (*retire)(unsigned i,int delivered);
} FcMessageQueue;

void fc_service_messages(const FcMessageQueue *queue,uint32_t pending,uint16_t elapsed);

typedef struct {
    void *context;
    uint32_t (*field)(uint32_t actor,FcMessageSelector selector);
    uint32_t (*identity)(uint32_t actor);
    uint32_t (*next)(uint32_t actor);
    void (*send)(void *ctx,uint32_t actor,uint32_t identity);
} FcMessageRoster;

FcMessageRoute fc_message_route(FcMessageSelector selector,uint32_t command);
void fc_notify_actors(const FcMessageRoster *roster,uint32_t first,FcMessageSelector selector,uint32_t value);
#endif
