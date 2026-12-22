/* Fixed-format text clients. The guest stream has three independent
 * fields for the write cursor, bytes still available and the origin.
 * A negative count sends the terminator through the overflow writer. */
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_formatio.h"

int fc_native_format_allowed(uint32_t address,int console);
void fc_native_crt_format(void);

static inline void format_call(uint32_t site,recomp_func_t target) {
    const uint32_t owner=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    target();
    g_cur_func=owner;
    (void)site;
}

void fc_guest_bufferformat(void) {
    const uint32_t top=g_esp;
    const uint32_t format=MEM32(top+8);
    if (!fc_native_format_allowed(format,0)) {
        g_eax=UINT32_MAX;
        g_esp=top+4;
        return;
    }
    const uint32_t stream=top-32,output=MEM32(top+4),values=top+12;
    player_flags(FK_CMP,top,32,top<32);
    MEM32(stream+8)=output;
    MEM32(stream)=output;
    MEM32(stream-4)=g_esi;
    MEM32(stream-8)=g_eax=values;
    MEM32(stream-12)=g_ecx=format;
    MEM32(stream-16)=g_edx=stream;
    MEM32(stream+12)=0x42;
    MEM32(stream+4)=0x7fffffffu;
    g_esp=stream-16;
    format_call(0x47752f,fc_native_crt_format);
    g_esi=g_eax;
    const uint32_t room=MEM32(stream+4);
    g_eax=room-1;
    player_flags(FK_DEC,room,1,(g_esp+12)<g_esp);
    MEM32(stream+4)=g_eax;
    if (g_eax>>31) {
        MEM32(stream-8)=g_ecx=stream;
        MEM32(stream-12)=0;
        g_esp=stream-12;
        format_call(0x477559,FC_ENTRY(fc_guest_streamput));
    } else {
        const uint32_t end=MEM32(stream);
        MEM8(end)=0;
    }
    g_eax=g_esi;
    g_esi=MEM32(stream-4);
    player_add(stream,32);
    g_esp=top+4;
}

static inline void install_format(uint32_t slot,uint32_t handler) {
    /* Floating-point output was retired. All six slots retain the CRT
       fallback. Keep the installation order and the returned address. */
    handler=0x47fc70;
    MEM32(slot)=handler;
}
void fc_guest_formatinit(void) {
    g_eax=0x47fc70;
    install_format(0x49790c,0x47bb00);
    install_format(0x497908,g_eax);
    install_format(0x497910,0x47bb90);
    install_format(0x497914,0x47baa0);
    install_format(0x497918,0x47bb70);
    install_format(0x49791c,g_eax);
    g_esp+=4;
}
