/* Arena releases insert two boundaries without disturbing adjacent pairs. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "resources/native_pool.h"

static void insert_pair(uint32_t index,uint32_t last) {
    enum { CAPACITY=516 };
    uint32_t original[CAPACITY+2],fields[CAPACITY+2];
    for (unsigned i=0;i<CAPACITY+2;i++) original[i]=0x12340000u+64*i;
    memcpy(fields,original,sizeof fields);

    uint32_t first=original[index+1]+4,limit=original[index+1]+40;
    fc_arena_insert_pair(fields+1,index,last,first,limit);
    /* Leave the base, earlier holes, both guards and unused slots alone. */
    assert(!memcmp(fields,original,(index+2)*sizeof *fields));
    assert(fields[index+2]==first);
    assert(fields[index+3]==limit);
    assert(!memcmp(fields+index+4,original+index+2,(last-index)*sizeof *fields));
    assert(!memcmp(fields+last+4,original+last+4,(CAPACITY-last-2)*sizeof *fields));
}

int main(void) {
    /* Include every short overlap, longer moves and the last usable slot.
       A first hole keeps the arena base. A split also keeps its prefix. */
    for (uint32_t last=1;last<=513;last++) {
        insert_pair(0,last);
        insert_pair(513-last,513);
    }
    return 0;
}
