#include "native_expression.h"
#include <limits.h>

/* All bit patterns are valid words. Use wide signed values only where
 * the language requires signed order or truncation towards zero. */
static int64_t number(uint32_t word) {
    return (int64_t)(word^0x80000000u)-INT64_C(2147483648);
}

static uint32_t immediate(FcExpression *s,const FcExprHost *h,unsigned op) {
    unsigned width=op==EX_WORD?4:op==EX_SHORT?2:1;
    uint32_t raw=0;
    for (unsigned i=0;i<width;i++)
        raw=(raw<<8)|h->byte_at(s->cursor++,0);
    if (h->intermediate) h->intermediate(op,raw);
    if (op==EX_NEGATIVE) return ~raw;
    if (op==EX_EXTENDED) return raw+128;
    if (op==EX_SHORT) return (raw^0x8000u)-0x8000u;
    return raw;
}

/* Return true for a load or a mutation yielding the original index.
 * Assignment alone consumes both arguments without producing a value. */
static int variable(FcExpression *s,const FcExprHost *h,unsigned op) {
    int load=op<=EX_READ_USER;
    int assign=op>=EX_SET_GLOBAL && op<=EX_SET_USER;
    /* Each group of four opcodes has the same bank order. EX_BRANCH
     * offsets the increment, decrement and assignment groups by one. */
    unsigned shifted=op>=EX_INC_GLOBAL && op<=EX_SET_USER;
    FcExprBank bank=(FcExprBank)((op-shifted)&3u);
    /* Read and assignment follow a reference. Arithmetic changes the
     * slot itself. One script timer unit equals five mission time units. */
    int indirect=bank==EX_REFERENCE && (load || assign);
    uint32_t p=h->resolve(bank,s->right,indirect,op);
    unsigned unit=bank==EX_TIMER?5:1;
    if (load) {
        uint32_t raw=h->read(p);
        if (h->intermediate) h->intermediate(op,raw);
        s->right=(uint32_t)(number(raw)/unit);
        return 1;
    }
    uint32_t amount=(op<=EX_DEC_USER?1:s->left)*unit;
    uint32_t value=amount;
    if (!assign) {
        int subtract=(op>=EX_DEC_GLOBAL && op<=EX_DEC_USER) || op>=EX_SUB_GLOBAL;
        uint32_t old=h->read(p);
        value=subtract?old-amount:old+amount;
    }
    h->write(s,op,p,value);
    return !assign;
}

static int calculate(FcExpression *s,const FcExprHost *h,unsigned op) {
    uint32_t a=s->left,b=s->right;
    int64_t x=number(a), y=number(b);
    switch (op) {
    case EX_EQUAL:    s->right=x==y; break;
    case EX_UNEQUAL:  s->right=x!=y; break;
    case EX_GREATER:  s->right=x>y;  break;
    case EX_AT_LEAST: s->right=x>=y; break;
    case EX_LESS:     s->right=x<y;  break;
    case EX_AT_MOST:  s->right=x<=y; break;
    case EX_PLUS:     s->right=a+b;  break;
    case EX_MINUS:    s->right=a-b;  break;
    case EX_TIMES:    s->right=a*b;  break;
    case EX_DIVIDE:
    case EX_MODULO:
        if (!y || (x==INT32_MIN && y==-1)) return 0;
        s->right=(uint32_t)(op==EX_DIVIDE?x/y:x%y);
        break;
    case EX_BOTH:     s->right=a && b; break;
    case EX_EITHER:   s->right=a || b; break;
    default: return 0;
    }
    if (h->intermediate) h->intermediate(op,s->right);
    return 1;
}

/* Bytes 128..255 push small literals. Other opcodes pop up to three
 * operands in reverse order. For an assignment the program supplies
 * the value first and the variable index last. */
FcExprExit fc_expression_run(FcExpression *s,const FcExprHost *h,unsigned op) {
    if (s->depth>FC_EXPR_SLOTS) return EX_INVALID;
    for (;;) {
        if (op==EX_NEXT) {
            if (!h->byte_at(s->cursor,0)) {
                /* A command may consume the initial sentinel. The PC
                 * still returns a separate word in this case. */
                s->result=s->depth?h->operand(s->depth-1):h->empty_result();
                return EX_NORMAL;
            }
            op=EX_FETCH;
        }
        if (op==EX_FETCH) {
            op=h->byte_at(s->cursor++,1);
            if (!op) return EX_INVALID;
            if (op<128) {
                unsigned n=(op>=EX_NEGATE)+(op>=EX_SET_GLOBAL)+(op>=EX_FIRST_COMMAND);
                if (s->depth<n) return EX_INVALID;
                if (n>=1) s->right=h->operand(--s->depth);
                if (n>=2) s->left=h->operand(--s->depth);
                if (n>=3) s->target=h->operand(--s->depth);
            }
            if (h->decoded) h->decoded(s,op);
        }
        int produce=1;
        if (op==EX_PUSH) {
            /* The result has already been computed by the caller. */
        } else if (op>=128) s->right=op&127;
        else if (op<=EX_WORD) s->right=immediate(s,h,op);
        else if (op==EX_EVENT) s->right=s->event;
        else if (op==EX_BRANCH || op==EX_JUMP) {
            /* Offsets start at the offset byte, which is not read when
             * a conditional jump falls through. */
            if (op==EX_BRANCH && s->right) ++s->cursor;
            else {
                uint32_t distance=h->byte_at(s->cursor,0);
                if (h->intermediate) h->intermediate(op,distance);
                s->cursor+=distance;
            }
            produce=0;
        } else if (op==EX_NEGATE) s->right=!s->right;
        else if (op==EX_SIGNED_BYTE) s->right=(h->sample(s->right,1)^128u)-128u;
        else if (op==EX_RANDOM) {
            /* Nonnegative operands read an existing sample. Only a
             * negative bound consumes a fresh draw from the host. */
            if (number(s->right)>=0) s->right=h->sample(s->right&31,0);
            else {
                uint32_t draw=h->invoke(s,op);
                uint32_t magnitude=number(draw)<0?0u-draw:draw;
                if (h->intermediate) h->intermediate(op,draw);
                if (magnitude==0x80000000u && s->right==UINT32_MAX) return EX_INVALID;
                s->right=(uint32_t)(number(magnitude)%number(s->right));
                s->left=magnitude;
            }
        } else if ((op>=EX_READ_GLOBAL && op<=EX_SET_USER) ||
                   (op>=EX_ADD_GLOBAL && op<=EX_SUB_USER)) {
            produce=variable(s,h,op);
        } else if (op>=EX_EQUAL && op<=EX_EITHER) {
            if (!calculate(s,h,op)) return EX_INVALID;
        } else if (op==EX_FINISH) {
            if (!s->left) {
                s->result=s->right;
                return EX_EARLY;
            }
            produce=0;
        } else if (op==EX_QUERY || (op>=EX_SPEECH && op<=EX_PRIORITY_OWNER) ||
                   (op>=EX_FIRST_COMMAND && op<=EX_LAST_COMMAND)) {
            uint32_t result=h->invoke(s,op);
            produce=op==EX_QUERY || op==EX_SPEECH_OWNER || op==EX_PRIORITY_OWNER;
            if (produce) s->right=result;
        } else produce=0; /* Two reserved bytes and the three-pop defaults. */
        if (produce) {
            if (s->depth>=FC_EXPR_SLOTS) return EX_INVALID;
            h->push(s->depth++,s->right);
        }
        op=EX_NEXT;
    }
}
