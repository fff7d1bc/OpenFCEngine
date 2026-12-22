/* PC device lifecycle, polling and assignment logic. The original
   sampling and pad-merge callers retain ownership of tape and pad policy. */
#include "rewrite_inputsvc_frame.h"
#include "native_controls.h"

enum {
    IP_GUIDS=0x49fd68, IP_HANDLES=0x49fd88, IP_VALID=0x49fd90, IP_STATES=0x49fd98,
    IP_FORCE=0x49fe38, IP_PARENT=0x49fe3c, IP_EFFECTS=0x49fe40, IP_COUNT=0x49fe4c,
    IP_LEVEL=0x4897c0, IP_STATE_BYTES=80,
    IP_WINDOW=0x4a0054, IP_INSTANCE=0x4a005c, IP_KEYS=0x4a01a4, IP_ENABLED=0x4a01ac,
    IP_KEYCODES=0x48b288, IP_BINDINGS=0x511c20, IP_SPECIAL=0x48afa0,
    IP_DEBUG=0x5144ac, IP_KEY=0x514690
};

void fc_guest_joycount(void) {
    g_eax=ip_word(IP_COUNT);
    g_esp+=4;
}

static int ip_failed(void) {
    player_sub(g_eax,g_ebx);
    return (int32_t)g_eax<(int32_t)g_ebx;
}

static int ip_start_devices(uint32_t frame) {
    ip_call(0x41259d,FC_ENTRY(fc_guest_joyrelease),0);
    g_eax=MEM32(frame+68);
    ip_push(g_ebx); ip_push(IP_PARENT); ip_push(0x500); ip_push(g_eax);
    ip_call(0x4125b2,FC_ENTRY(fc_guest_inputcreatehost),0);
    if (ip_failed()) return 0;

    g_eax=ip_word(IP_PARENT);
    ip_push(1); ip_push(IP_GUIDS); ip_push(0x412800);
    g_ecx=ip_word(g_eax);
    ip_push(4); ip_push(g_eax);
    ip_service(0x4125db,g_ecx+16);
    if (ip_failed()) return 0;
    g_edx=ip_word(IP_COUNT);
#if FC_INPUTSVC_DESKTOP
    /* Pads belong to the host. This legacy interface enumerates only
       mice and keyboards, neither of which matches the joystick request. */
    if (g_edx) fc_desktop_reject(0x4125ec);
#endif
    return 1;
}

void fc_guest_joysetup(void) {
    g_esp-=48;
    ip_push(g_ebx); ip_push(g_ebp); ip_push(g_esi);
    g_ebx=0;
    player_test(0);
    ip_push(g_edi);
    MEM32(g_esp+16)=0;
    g_eax=ip_start_devices(g_esp);
    g_edi=ip_pop(); g_esi=ip_pop(); g_ebp=ip_pop(); g_ebx=ip_pop();
    ip_drop(48);
    g_esp+=4;
}

void fc_guest_joyrelease(void) {
    static const uint32_t effects[]={0x41275c,0x412771,0x412786};
    ip_push(g_ebx); ip_push(g_esi); ip_push(g_edi);
    ip_push(0x48981c);
    ip_service(0x412748,IP_DEBUG);
    g_ebx=0;
    for (unsigned i=0;i<3;i++) {
        uint32_t slot=IP_EFFECTS+4*i;
        g_eax=ip_word(slot);
        player_sub(g_eax,0);
        if (g_eax) {
            uint32_t table=ip_word(g_eax);
            if (i==1) g_edx=table;
            else g_ecx=table;
            ip_push(g_eax);
            ip_service(effects[i],table+8);
            ip_store(slot,0);
        }
    }

    g_eax=ip_word(IP_COUNT);
    g_edi=0;
    player_sub(g_eax,0);
    if ((int32_t)g_eax>0) {
        g_esi=IP_HANDLES;
        do {
            g_eax=ip_word(g_esi);
            player_sub(g_eax,0);
            if (g_eax) {
                g_edx=ip_word(g_eax);
                ip_push(g_eax);
                ip_service(0x4127a8,g_edx+0x20);
                /* Unacquire can change the current pointer. */
                g_eax=ip_word(g_esi);
                ip_push(g_eax);
                g_ecx=ip_word(g_eax);
                ip_service(0x4127b0,g_ecx+8);
                ip_store(g_esi,0);
            }
            g_eax=ip_word(IP_COUNT);
            ++g_edi;
            g_esi+=4;
            player_sub(g_edi,g_eax);
        } while ((int32_t)g_edi<(int32_t)g_eax);
    }
    g_eax=ip_word(IP_PARENT);
    ip_store(IP_COUNT,0);
    player_sub(g_eax,0);
    if (g_eax) {
        g_edx=ip_word(g_eax);
        ip_push(g_eax);
        ip_service(0x4127d4,g_edx+8);
        ip_store(IP_PARENT,0);
    }
    g_edi=ip_pop();
    ip_store(IP_FORCE,0);
    g_esi=ip_pop();
    ip_store(IP_LEVEL,7500);
    g_ebx=ip_pop();
    g_esp+=4;
}

/* The callback pops both arguments and always requests continuation.
   Keep the four GUID loads interleaved with stores even for aliases. */
void fc_guest_joyenumerate(void) {
    g_edx=MEM32(g_esp+8);
    player_test(g_edx);
    if (g_edx) {
        g_ecx=ip_word(IP_COUNT);
        g_eax=g_edx+16*g_ecx;
        ip_store(IP_COUNT,++g_ecx);
        g_ecx=MEM32(g_esp+4);
        player_add(g_ecx,4);
        g_ecx+=4;
        for (unsigned k=0;k<12;k+=4) {
            g_edx=ip_word(g_ecx+k);
            ip_store(g_eax+k,g_edx);
        }
        g_ecx=ip_word(g_ecx+12);
        ip_store(g_eax+12,g_ecx);
    }
    g_eax=1;
    g_esp+=12;
}

void fc_guest_joyacquire(void) {
    g_eax=ip_word(IP_HANDLES+4*MEM32(g_esp+4));
    player_test(g_eax);
    if (g_eax) {
        g_ecx=ip_word(g_eax);
        ip_push(g_eax);
        ip_service(0x412893,g_ecx+0x1c);
        player_test(g_eax);
        g_edx=(int32_t)g_eax>=0;
        g_eax=g_edx;
    }
    g_esp+=4;
}

static unsigned ip_read_state(void) {
    g_eax=ip_word(IP_HANDLES+4*g_esi);
    player_test(g_eax);
    if (!g_eax) return 0;
    g_ecx=ip_word(g_eax);
    ip_push(g_eax);
    ip_service(0x412b93,g_ecx+0x64);
    player_test(g_eax);
    uint32_t retry=0x412ba2;
    if ((int32_t)g_eax>=0) {
        g_eax=ip_word(IP_HANDLES+4*g_esi);
        g_ecx=IP_STATE_BYTES*g_esi;
        g_edx=ip_word(g_eax);
        player_add(g_ecx,IP_STATES);
        g_ecx+=IP_STATES;
        ip_push(g_ecx); ip_push(IP_STATE_BYTES); ip_push(g_eax);
        ip_service(0x412bd0,g_edx+0x24);
        player_test(g_eax);
        if ((int32_t)g_eax>=0) return 1;
        retry=0x412bdf;
    }
    /* Only DIERR_INPUTLOST retries Acquire. Even a successful retry
       leaves this sample invalid until the next successful state read. */
    player_sub(g_eax,0x8007001eu);
    if (g_eax==0x8007001eu) {
        ip_push(g_esi);
        ip_call(retry,FC_ENTRY(fc_guest_joyacquire),4);
    }
    return 0;
}
void fc_guest_joyread(void) {
    ip_push(g_esi);
    g_esi=MEM32(g_esp+8);
    unsigned valid=ip_read_state();
    ip_store(IP_VALID+4*g_esi,valid);
    g_esi=ip_pop();
    g_esp+=4;
}

/* All four switch destinations use the entry frame directly. The X+
   and Y- paths leave the signed axis value above AL. X- and Y+ leave
   the byte offset into the state array there instead. */
static void ip_axis(unsigned direction) {
    uint32_t offset=IP_STATE_BYTES*g_eax;
    uint32_t field=IP_STATES+offset+(direction>=2?4:0);
    uint32_t axis=ip_word(field);
    if (direction==1 || direction==2) {
        if (direction==1) g_ecx=offset;
        else g_edx=offset;
        g_eax=axis;
    } else {
        g_ecx=axis;
        g_eax=offset;
    }
    player_test(axis);
    g_eax=ip_low(g_eax,fc_axis_pressed((int32_t)axis,direction));
    g_esp+=4;
}
void fc_guest_resume_joybutton_0(void) { ip_axis(0); }
void fc_guest_resume_joybutton_1(void) { ip_axis(1); }
void fc_guest_resume_joybutton_2(void) { ip_axis(2); }
void fc_guest_resume_joybutton_3(void) { ip_axis(3); }

void fc_guest_joybutton(void) {
    g_eax=MEM32(g_esp+4);
    g_ecx=ip_word(IP_HANDLES+4*g_eax);
    if (!g_ecx) goto up;
    g_ecx=ip_word(IP_VALID+4*g_eax);
    if (!g_ecx) goto up;
    g_ecx=MEM32(g_esp+8);
    g_edx=g_ecx-18;
    player_sub(g_edx,3);
    if (g_edx<=3) {
        /* Button codes 18..21 already encode X-, X+, Y-, Y+ in order. */
        ip_axis(g_edx);
        return;
    }
    if (g_ecx<17) {
        g_edx=IP_STATE_BYTES*g_eax;
        uint32_t raw=ip_byte(IP_STATES+48+g_edx+g_ecx);
        g_eax=ip_low(g_eax,raw>>7);
        /* SHR AL,7 derives parity from the one-bit result. Both supplied
           PCs clear PF for a pressed button and preserve bit 6 in CF. */
        player_shift(raw>>7,(raw>>6)&1);
        g_esp+=4;
        return;
    }
up:
    g_eax=ip_low(g_eax,0);
    ip_byte_flags(0,0);
    g_esp+=4;
}

/* Sites identify call locations only. The scan order and action policy
   are shared with the host tests, independent of PC callback addresses. */
static const uint32_t ip_poll_sites[]={
    0x416143,0x416159,0x416170,0x416187,0x41619e,
    0x4161b5,0x4161cc,0x4161e3,0x4161fa,0x416211,
    0x416228,0x41623f,0x416256,0x41626d,0x416286
};
_Static_assert(sizeof ip_poll_sites/sizeof *ip_poll_sites==FC_INPUT_POLLS,"missing input site");

void fc_guest_inputactions(void) {
    ip_push(g_ebx); ip_push(g_esi);
    g_esi=MEM32(g_esp+12);
    ip_push(g_edi); ip_push(g_esi);
    g_ebx=0;
    player_test(0);
    ip_call(0x41612a,FC_ENTRY(fc_guest_joyread),4);
    player_sub(g_esi,1);
    g_edi=IP_BINDINGS+(g_esi==1?128:0);

    for (unsigned i=0;i<FC_INPUT_POLLS;i++) {
        FcBindingPoll poll=fc_binding_poll(i);
        uint32_t binding=g_edi+8*poll.slot;
        uint32_t player=g_esi;
        if (poll.action==FC_INPUT_ESCAPE) {
            binding=IP_SPECIAL;
            player=0;
        } else if (i==FC_PERSONAL_BINDINGS-1) {
            player_add(g_edi,8*poll.slot);
            g_edi=binding;
        } else if (i) {
            /* LEA rotates through the three caller-saved registers. */
            switch (i%3) {
            case 1: g_eax=binding; break;
            case 2: g_ecx=binding; break;
            default:g_edx=binding; break;
            }
        }
        ip_push(binding); ip_push(player);
        ip_call(ip_poll_sites[i],FC_ENTRY(fc_guest_inputbinding),8);
        ip_byte_flags(g_eax,g_eax);
        if (g_eax&255u) {
            g_ebx|=poll.action;
            /* The first set bit uses MOV. The remaining sites use OR. */
            if (i) player_test(g_ebx);
        }
    }
    g_edi=ip_pop();
    g_eax=g_ebx;
    g_esi=ip_pop(); g_ebx=ip_pop();
    g_esp+=4;
}

void fc_guest_inputbinding(void) {
    ip_push(g_esi);
    g_esi=MEM32(g_esp+12);
    g_eax=ip_word(g_esi);
    if (!g_eax) {
        player_sub(0,0);
        g_edx=ip_word(g_esi+4);
        ip_push(g_edx);
        ip_service(0x4162f3,IP_KEY);
        g_eax>>=15;
        ip_byte_flags(g_eax,1);
        g_eax&=0xffffff01u;
    } else {
        --g_eax;
        if (g_eax) goto inactive;
        g_eax=ip_byte(IP_ENABLED);
        ip_byte_flags(g_eax,g_eax);
        if (!g_eax) goto inactive;
        ip_call(0x4162b8,FC_ENTRY(fc_guest_joycount),0);
        player_test(g_eax);
        if (!g_eax) goto inactive;
        /* A single device is shared. Re-read the count before routing. */
        ip_call(0x4162c5,FC_ENTRY(fc_guest_joycount),0);
        player_sub(g_eax,1);
        if (g_eax==1) {
            g_eax=0;
            player_test(0);
        } else g_eax=MEM32(g_esp+8);
        g_ecx=ip_word(g_esi+4);
        ip_push(g_ecx); ip_push(g_eax);
        ip_call(0x4162dc,FC_ENTRY(fc_guest_joybutton),8);
        ip_byte_flags(g_eax,g_eax);
        g_eax=ip_low(g_eax,!!(g_eax&255u));
    }
    goto done;
inactive:
    g_eax=ip_low(g_eax,0);
    ip_byte_flags(0,0);
done:
    g_esi=ip_pop();
    g_esp+=4;
}

void fc_guest_inputrelease(void) {
    g_eax=ip_low(g_eax,ip_byte(IP_ENABLED));
    ip_byte_flags(g_eax,g_eax);
    if (g_eax&255u) ip_call(0x416319,FC_ENTRY(fc_guest_joyrelease),0);
    g_eax=0;
    player_test(0);
    g_esp+=4;
}

/* These latches are reset even when device creation fails. Keep the
   setup result in EAX and preserve the original order of the stores. */
void fc_guest_inputsetup(void) {
    g_eax=ip_word(IP_WINDOW);
    g_ecx=ip_word(IP_INSTANCE);
    ip_push(g_eax); ip_push(g_ecx);
    ip_call(0x41633d,FC_ENTRY(fc_guest_joysetup),0);
    g_edx=0;
    ip_drop(8);
    ip_store(IP_KEYS,0);
    ip_store8(IP_ENABLED,1);
    ip_store16(IP_KEYS+4,0);
    g_esp+=4;
}

/* F10 modifies six independent key edges. A newly pressed key wins
   only while the modifier is held. Later keys can replace this winner. */
void fc_guest_inputshortcuts(void) {
    g_esp-=8;
    ip_push(g_ebx); ip_push(g_ebp); ip_push(g_esi); ip_push(g_edi);
    player_sub(g_esp+24,8);
    ip_push(0x79);
    ip_service(0x416369,IP_KEY);
    g_ebp=IP_KEYCODES-1;
    g_eax&=0x8000;
    g_esi=0;
    MEM32(g_esp+20)=g_eax;
    MEM32(g_esp+16)=0;
    player_sub(1,IP_KEYS);
    g_ebx=1u-IP_KEYS;
    do {
        g_edi=1+g_esi;
        g_eax=(uint32_t)(int8_t)ip_byte(g_edi+g_ebp);
        ip_push(g_eax);
        ip_service(0x41639b,IP_KEY);
        uint32_t slot=IP_KEYS+g_esi;
        uint8_t previous=ip_byte(slot);
        int down=(g_eax&0x8000u)!=0;
        enum FcShortcutState next=fc_shortcut_transition(previous,down);
        g_eax=ip_low(g_eax,previous);
        if (!down) g_ecx=next;
        if (next==FC_KEY_PRESSED) g_eax=MEM32(g_esp+20);
        ip_store8(slot,next);
        if (next==FC_KEY_PRESSED && g_eax) MEM32(g_esp+16)=g_edi;
        ++g_esi;
        player_sub(g_esi,6);
    } while (g_esi<6);
    g_eax=MEM32(g_esp+16);
    g_edi=ip_pop(); g_esi=ip_pop(); g_ebp=ip_pop(); g_ebx=ip_pop();
    ip_drop(8);
    g_esp+=4;
}
