/* Program fixtures supply only the external effects of an instruction. */
#ifndef FC_TEST_SCRIPT_QUERIES_H
#define FC_TEST_SCRIPT_QUERIES_H
#include <stdint.h>

enum {
    EX_SPEECH=0x0c, EX_PRIORITY=0x0d, EX_READ_GLOBAL=0x10,
    EX_READ_TIMER=0x12, EX_READ_USER=0x13, EX_INC_USER=0x18,
    EX_SET_GLOBAL=0x1d, EX_SET_REFERENCE=0x1e, EX_SET_USER=0x20,
    EX_EQUAL=0x21, EX_GREATER=0x23, EX_SPAWN_ID=0x3c
};

typedef struct {
    uint32_t (*draw)(void);
    uint32_t (*speech)(uint32_t key,uint32_t owner,int owned,int priority);
    uint32_t (*query)(uint32_t number,uint32_t owner,uint32_t field);
    void (*send)(uint32_t kind,uint32_t key,uint32_t command,uint32_t value);
} FcScriptQueries;

void fc_test_load_rules(uint32_t item,uint32_t (*draw)(void));
void fc_test_rule_uses(uint32_t row,uint32_t command,uint32_t uses);
uint32_t fc_test_attribute(uint32_t number,uint32_t owner,uint32_t field);
uint32_t fc_test_program_run(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner,
                             const FcScriptQueries *queries);
#endif
