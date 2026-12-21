/* Animation state and the actor's shared four-slot command queue. Keep
   descriptor reads, nested calls and the small event packet observable. */
#include "rewrite_anim_layout.h"
#include "rewrite_anim_frame.h"

void fc_guest_clip_select(void) {
    uint32_t sp=g_esp,state=MEM32(sp+4);
    uint32_t table=get_word(state);
    g_ecx=state;
    if (!table) {
        g_eax=g_edx=0;
        player_test(0);
        g_esp=sp+4;
        return;
    }
    uint32_t index=MEM32(sp+8);
    MEM32(sp-4)=g_ebx;
    set_byte(state+PC_ANIM_INDEX,index);
    uint32_t descriptor=table+PC_CLIP_BYTES*index;
    uint32_t request=MEM32(sp+12);
    set_word(state+PC_ANIM_CLIP,descriptor);
    FcClipStart start=fc_clip_start(request);
    if (!start.carry) set_word(state+PC_ANIM_BUDGET,0);
    set_byte(state+PC_ANIM_DIRECTION,start.direction);
    set_short(state+PC_ANIM_END,get_short(descriptor+(start.use_last?PC_CLIP_LAST:PC_CLIP_FIRST)));
    uint32_t first=get_short(descriptor+PC_CLIP_FIRST);
    uint32_t last=get_short(descriptor+PC_CLIP_LAST);
    if (fc_anim_descending(first,last)) {
        set_byte(state+PC_ANIM_DIRECTION,fc_clip_reverse(get_byte(state+PC_ANIM_DIRECTION)));
    }
    first=get_short(descriptor+PC_CLIP_FIRST);
    uint32_t flags=get_byte(state+PC_ANIM_FLAGS);
    set_short(state+PC_ANIM_FRAME,first);
    uint32_t extra_flags=MEM8(sp+16);
    flags|=extra_flags;
    set_byte(state+PC_ANIM_FLAGS,flags);
    g_eax=descriptor;
    g_edx=byte_low(short_low(request,first),extra_flags);
    player_flags(FK_NARROW(FK_TEST,24),flags<<24,flags<<24,0);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_clip_initialize(void) {
    uint32_t sp=g_esp,header=MEM32(sp+4),state=MEM32(sp+8);
    if (!header) {
        g_eax=state;
        set_word(state,0);
        player_test(0);
    } else {
        MEM32(sp-4)=g_esi;
        g_esi=state;
        set_word(state,header+4);
        g_edx=byte_low(g_edx,get_byte(header));
        uint32_t forward=MEM8(sp+12)!=0;
        g_ecx=MEM32(sp+16);
        set_byte(state+PC_ANIM_HEADER,g_edx);
        g_eax=forward?1:~0u;
        player_flags(FK_DEC,forward?2:0,1,0);
        player_call(FC_ENTRY(fc_guest_clip_select),sp-24,4,state,g_ecx,g_eax,0);
        set_word(state+PC_ANIM_BUDGET,0);
        set_byte(state+PC_ANIM_FLAGS,0);
        g_esi=MEM32(sp-4);
    }
    g_esp=sp+4;
}

void fc_guest_remove_pair(void) {
    uint32_t sp=g_esp,actor=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    uint32_t next=MEM32(sp+8)+1;
    g_edx=next;
    player_sub(next,FC_INBOX_SIZE);
    if ((next>>31) || next<FC_INBOX_SIZE) {
        uint32_t slot=pc_inbox_slot(actor,next-1);
        uint32_t left=FC_INBOX_SIZE-next;
        do {
            g_edx=short_low(g_edx,get_short(slot+PC_MESSAGE_BYTES));
            set_short(slot,g_edx);
            slot+=PC_MESSAGE_BYTES;
        } while (--left);
        g_eax=slot;
        g_ecx=0;
        player_flags(FK_DEC,1,1,slot<2);
    }
    /* Leave the last payload untouched even if the queue becomes empty. */
    set_byte(pc_inbox_slot(actor,FC_INBOX_SIZE-1),0);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_clip_queue(void) {
    uint32_t sp=g_esp,actor=MEM32(sp+4);
    MEM32(sp-4)=g_ebx; MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi; MEM32(sp-16)=g_edi;
    g_ebp=0; g_ebx=2; g_esi=MEM32(sp+8);
    g_eax=g_edi=pc_inbox_slot(actor,0);
    for (;;) {
        if (g_ebp==FC_INBOX_SIZE) {player_sub(g_ebp,FC_INBOX_SIZE);break;}
        g_ecx=get_byte(g_edi);
        if (!g_ecx) {player_test(0);break;}
        FcFrameCommand action=fc_frame_command(g_ecx);
        g_eax=get_byte(g_edi+PC_MESSAGE_ARGUMENT);
        if (action==FC_PASS) {
            g_ecx-=0x34;
            g_ebp++;
            g_edi+=PC_MESSAGE_BYTES;
            continue;
        }
        if (action==FC_SELECT_CLIP) {
            player_sub(g_ecx,0x32);
            g_ecx=0;
            player_call(FC_ENTRY(fc_guest_clip_select),sp-36,4,g_esi,g_eax,1,0);
        } else {
            uint32_t flags=get_byte(g_esi+PC_ANIM_FLAGS);
            flags=fc_frame_flags(action,flags);
            g_edx=byte_low(g_edx,flags);
            set_byte(g_esi+PC_ANIM_FLAGS,flags);
            set_short(g_esi+PC_ANIM_FRAME,g_eax);
            player_test(g_eax);
        }
        g_ecx=actor;
        player_call(FC_ENTRY(fc_guest_remove_pair),sp-28,2,actor,g_ebp,0,0);
        /* Process the replacement pair at this index next. */
    }
    g_edi=MEM32(sp-16); g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8); g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_clip_event(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4); g_edx=MEM32(sp+8);
    g_ecx=g_eax&FC_EVENT_FRAME_MASK;
    player_sub(g_edx,g_ecx);
    if (g_edx==g_ecx) {
        g_edx=MEM32(sp+12);
        g_ecx=get_word(g_edx);
        player_sub(g_ecx,FC_EVENT_CURSOR_LIMIT);
        if (fc_event_fits(g_ecx)) {
            MEM32(sp-4)=g_esi;
            uint32_t payload=fc_event_payload(g_eax,g_ecx);
            g_ecx=MEM32(sp+16);
            set_word(g_ecx,get_word(g_ecx)|payload);
            uint32_t cursor=get_word(g_edx);
            g_eax=cursor+FC_EVENT_BITS;
            player_add(cursor,FC_EVENT_BITS);
            g_esi=MEM32(sp-4);
            set_word(g_edx,g_eax);
        }
    }
    g_esp=sp+4;
}

void fc_guest_frame_bounds(void) {
    uint32_t sp=g_esp,instance=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    uint32_t requested=MEM32(sp+8);
    g_eax=instance;
    g_ecx=signed_short(instance+0x48);
    player_sub(g_ecx,requested);
    if (g_ecx!=requested) {
        uint32_t model=get_word(instance);
        MEM32(sp-8)=g_edi;
        set_short(instance+0x48,requested);
        uint32_t offset=requested<<4;
        uint32_t radius=signed_short(get_word(model+0x34)+offset+0x14);
        set_word(instance+0x40,radius<<4);
        uint32_t start=get_short(get_word(model+0x34)+offset+0x10);
        set_short(instance+0x44,start);
        g_edx=get_word(model+0x34);
        g_ecx=short_low(offset,get_short(g_edx+offset+0x16));
        set_short(instance+0x46,g_ecx);
        player_shift((requested+1u)<<4,((requested+1u)>>28)&1u);
        g_edi=MEM32(sp-8);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_frame_socket(void) {
    uint32_t sp=g_esp,instance=MEM32(sp+4);
    MEM32(sp-4)=g_ebx; MEM32(sp-8)=g_esi; MEM32(sp-12)=g_edi;
    uint32_t model=get_word(instance),out=MEM32(sp+12);
    if (!model) {
        /* Preserve the interleaved copies even if output overlaps input. */
        player_add(instance,0x28);
        g_ecx=out;
        set_word(out,get_word(instance+0x28));
        g_edx=get_word(instance+0x2c);
        set_word(out+4,g_edx);
        g_eax=get_word(instance+0x30);
        set_word(out+8,g_eax);
    } else {
        uint32_t slot=MEM32(sp+8),point;
        if (get_word(model+12)&0x02000000) {
            uint32_t table=get_word(model+0x38);
            uint32_t frame=signed_short(instance+0x48);
            g_esi=slot;
            g_edx=frame*get_word(table)+slot;
            g_ecx=point=table+4+8*g_edx;
        } else {
            g_edi=slot;
            g_esi=get_word(model+0x1c);
            uint32_t frame=signed_short(instance+0x48);
            g_ebx=get_byte(model+0x30+slot);
            g_ecx=get_word(g_esi+4+4*frame);
            g_edx=point=g_ecx+4+8*g_ebx;
        }
        g_eax=instance+4;
        player_add(instance,4);
        player_call(FC_ENTRY(fc_guest_model_point),sp-28,3,g_eax,point,out,0);
    }
    g_edi=MEM32(sp-12); g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}
