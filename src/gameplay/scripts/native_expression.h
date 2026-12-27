/* A portable executor for the mission expression language. The host
 * supplies a byte stream, shared stack and the game's variable banks.
 * Variables can alias one another or a live stack slot. Never prefetch. */
#ifndef FC_NATIVE_EXPRESSION_H
#define FC_NATIVE_EXPRESSION_H
#include <stdint.h>

typedef enum {
    EX_NEGATIVE=0x01,
    EX_EXTENDED=0x02,
    EX_SHORT=0x03,
    EX_WORD=0x04,
    EX_EVENT=0x05,
    EX_NOP=0x06,
    EX_JUMP=0x08,
    EX_NEGATE=0x09,
    EX_SIGNED_BYTE=0x0a,
    EX_RANDOM=0x0b,
    EX_SPEECH=0x0c,
    EX_PRIORITY=0x0d,
    EX_SPEECH_OWNER=0x0e,
    EX_PRIORITY_OWNER=0x0f,
    EX_READ_GLOBAL=0x10,
    EX_READ_REFERENCE=0x11,
    EX_READ_TIMER=0x12,
    EX_READ_USER=0x13,
    EX_BRANCH=0x14,
    EX_INC_GLOBAL=0x15,
    EX_INC_REFERENCE=0x16,
    EX_INC_TIMER=0x17,
    EX_INC_USER=0x18,
    EX_DEC_GLOBAL=0x19,
    EX_DEC_REFERENCE=0x1a,
    EX_DEC_TIMER=0x1b,
    EX_DEC_USER=0x1c,
    EX_SET_GLOBAL=0x1d,
    EX_SET_REFERENCE=0x1e,
    EX_SET_TIMER=0x1f,
    EX_SET_USER=0x20,
    EX_EQUAL=0x21,
    EX_UNEQUAL=0x22,
    EX_GREATER=0x23,
    EX_AT_LEAST=0x24,
    EX_LESS=0x25,
    EX_AT_MOST=0x26,
    EX_PLUS=0x27,
    EX_MINUS=0x28,
    EX_TIMES=0x29,
    EX_DIVIDE=0x2a,
    EX_MODULO=0x2b,
    EX_BOTH=0x2c,
    EX_EITHER=0x2d,
    EX_FINISH=0x2e,
    EX_QUERY=0x2f,
    EX_ADD_GLOBAL=0x30,
    EX_ADD_REFERENCE=0x31,
    EX_ADD_TIMER=0x32,
    EX_ADD_USER=0x33,
    EX_SUB_GLOBAL=0x34,
    EX_SUB_REFERENCE=0x35,
    EX_SUB_TIMER=0x36,
    EX_SUB_USER=0x37,
    /* Commands pop selector, command and argument in reverse order.
     * EX_MESSAGE targets the owner at zero. Otherwise it normally selects
     * an actor number, with special commands routed by fc_message_route.
     * A group is independent of actor class and team. */
    EX_MESSAGE=0x38,
    EX_MESSAGE_GROUP=0x39,
    EX_MESSAGE_TEAM=0x3a,
    EX_SET_GRAPH_NODE_FLAG=0x3b,
    EX_SPAWN_ID=0x3c,
    EX_SPAWN_GROUP=0x3d,
    EX_EDIT_PROP=0x3e,
    EX_FIRST_COMMAND=EX_MESSAGE, EX_LAST_COMMAND=EX_EDIT_PROP,
    EX_FETCH=256, EX_PUSH, EX_NEXT
} FcExprOp;

typedef enum { EX_GLOBAL, EX_REFERENCE, EX_TIMER, EX_USER } FcExprBank;
typedef enum { EX_NORMAL, EX_EARLY, EX_INVALID } FcExprExit;
enum { FC_EXPR_SLOTS=8 };

typedef struct {
    uint32_t cursor, depth, event, owner, target, left, right, result;
} FcExpression;
typedef struct {
    uint8_t (*byte_at)(uint32_t cursor, int instruction);
    uint32_t (*operand)(unsigned index);
    uint32_t (*empty_result)(void);
    void (*push)(unsigned index, uint32_t value);
    /* Optional observers for instruction-level checks. */
    void (*decoded)(const FcExpression *, unsigned opcode);
    uint32_t (*resolve)(FcExprBank bank, uint32_t index, int indirect, unsigned opcode);
    uint32_t (*read)(uint32_t slot);
    void (*write)(const FcExpression *, unsigned opcode, uint32_t slot, uint32_t value);
    uint32_t (*sample)(uint32_t index, int single_byte);
    uint32_t (*invoke)(const FcExpression *, unsigned opcode);
    void (*intermediate)(unsigned opcode, uint32_t value);
} FcExprHost;

/* A continuation starts with arguments already consumed, except at
 * FETCH. PUSH publishes right and NEXT tests the following byte. */
FcExprExit fc_expression_run(FcExpression *s,const FcExprHost *h,unsigned op);
#endif
