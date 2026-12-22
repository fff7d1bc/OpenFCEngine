#ifndef FC_REWRITE_BYTE_COMMAND_H
#define FC_REWRITE_BYTE_COMMAND_H
#include "native_messages.h"
#include "rewrite_message_layout.h"
#include "core/abi/rewrite_transfer.h"

/* Platform direction and camera preset each copy one argument byte.
   Their adapters observe the field accesses and call the compactor at
   distinct sites. A removal shifts the next command into the same slot.
   Leave EAX untouched on an empty inbox. */
static inline void pc_consume_byte_command(uint32_t sp,unsigned command,
                                           uint32_t (*read_byte)(uint32_t),
                                           void (*apply_and_compact)(uint32_t)) {
    g_edi=0;
    do {
        g_ecx=read_byte(g_esi);
        player_test(g_ecx);
        if (!g_ecx) break;
        g_eax=read_byte(g_esi+PC_MESSAGE_ARGUMENT);
        if (g_ecx==command) {
            player_sub(g_ecx,command);
            MEM32(sp-16)=g_edi;
            MEM32(sp-20)=g_ebx;
            apply_and_compact(sp-24);
        } else {
            ++g_edi;
            g_esi+=PC_MESSAGE_BYTES;
        }
        player_sub(g_edi,FC_INBOX_SIZE);
    } while (g_edi<FC_INBOX_SIZE);
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}
#endif
