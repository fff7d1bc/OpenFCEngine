/* Preserve each PC boundary while using the shared inbox policy. Live
 * interior calls have already saved the original caller's EBX and ESI. */
#include "core/play_session.h"
#include "native_messages.h"
#include "native_commands.h"
#include "rewrite_message_guest.h"

static uint32_t msg_byte(uint32_t value,uint8_t low) {
    return (value&~255u)|low;
}

void fc_guest_message_filter(void) {
    uint32_t code=MEM32(g_esp+4);
    int ok=fc_message_allowed(code);
    g_eax=msg_byte(code,ok);
    if (ok) {
        uint32_t last=code<FC_CMD_REQUEST?FC_CMD_VISIBILITY:FC_CMD_CANCEL;
        msg_flags(FK_CMP,code,last,code<last);
    } else msg_flags(FK_NARROW(FK_TEST,24),0,0,0);
    g_esp+=4;
}

static uint8_t inbox_command(uint32_t actor,unsigned i) {
    return msg_read(pc_inbox_slot(actor,i)+PC_MESSAGE_COMMAND,1);
}

static void inbox_return(int accepted) {
    if (accepted) g_eax=msg_byte(g_eax,1);
    g_esi=MEM32(g_esp);
    g_ebx=MEM32(g_esp+4);
    g_esp+=12;
}

void fc_guest_resume_message_ack(void) {
    inbox_return(1);
}

void fc_guest_resume_message_slots(void) {
    uint8_t first;
    unsigned pos=fc_first_vacancy(g_esi,inbox_command,&first);
    g_ecx=pc_inbox_slot(g_esi,pos);
    if (pos<FC_INBOX_SIZE) {
        uint8_t value=MEM8(g_esp+20);
        g_edx=msg_byte(g_edx,value);
        msg_write(0x43b226,g_ecx+PC_MESSAGE_COMMAND,1,(uint8_t)g_ebx);
        msg_write(0x43b22a,g_ecx+PC_MESSAGE_ARGUMENT,1,value);
        msg_flags(FK_NARROW(pos?FK_CMP:FK_TEST,24),0,0,0);
        g_eax=1;
    } else {
        g_edx=msg_byte(g_edx,first);
        uint32_t spill=MEM32(g_esp+24);
        if (!spill) {
            g_eax=0;
            msg_flags(FK_NARROW(FK_TEST,24),0,0,0);
        } else {
            g_eax=MEM32(g_esp+20);
            msg_flags(FK_TEST,spill,spill,0);
            g_esp-=12;
            MEM32(g_esp)=g_esi;
            MEM32(g_esp+4)=g_ebx;
            MEM32(g_esp+8)=g_eax;
            msg_call(0x43b242,FC_ENTRY(fc_guest_message_defer));
            msg_flags(FK_ADD,g_esp,12,0);
            g_esp+=12;
        }
    }
    inbox_return(0);
}

void fc_guest_resume_message_filter(void) {
    g_esp-=4;
    MEM32(g_esp)=g_ebx;
    msg_call(0x43b1f7,FC_ENTRY(fc_guest_message_filter));
    g_esp+=4;
    if ((uint8_t)g_eax) fc_guest_resume_message_slots();
    else {
        msg_flags(FK_NARROW(FK_TEST,24),0,0,0);
        inbox_return(1);
    }
}

void fc_guest_message_admit(void) {
    MEM32(g_esp-4)=g_ebx;
    MEM32(g_esp-8)=g_esi;
    g_esp-=8;
    g_esi=MEM32(g_esp+12);
    g_ebx=MEM32(g_esp+16);
    uint8_t cls=msg_read(g_esi+PC_ACTOR_CLASS,1);
    FcMessagePolicy policy=fc_message_policy(cls);
    /* Two legacy dispatch registers can reach the filter or the
     * immediate no-op return. Neither needs the original switch table. */
    if (cls>=2 && cls<=23) {
        g_eax=cls-2;
        g_ecx=cls<=4?0:cls==7?1:cls==15?2:cls==18?3:cls==21?4:cls==23?5:6;
        msg_flags(FK_TEST,0,0,0);
    }
    if (policy==FC_LIMIT_COMMANDS) fc_guest_resume_message_filter();
    else if (policy==FC_ACCEPT_SILENTLY) inbox_return(1);
    else fc_guest_resume_message_slots();
}

void fc_guest_message_defer(void) {
    uint32_t actor=MEM32(g_esp+4),code=MEM32(g_esp+8),value=MEM32(g_esp+12);
    uint32_t mask=msg_read(PC_RETRY_MASK,4);
    FcRetryReservation reservation=fc_reserve_message(mask);
    if (reservation.slot==FC_RETRY_SLOTS) {
        g_eax=msg_byte(g_eax,0);
        g_edx=mask;
        msg_flags(FK_NARROW(FK_TEST,24),0,0,0);
    } else {
        uint32_t p=pc_retry_slot(reservation.slot);
        uint32_t updated=reservation.occupied;
        msg_write(0x43b2be,PC_RETRY_MASK,4,updated);
        msg_write(0x43b2c8,p+PC_MESSAGE_COMMAND,1,code);
        msg_write(0x43b2ce,p+PC_RETRY_ACTOR,4,actor);
        msg_write(0x43b2d1,p+PC_MESSAGE_ARGUMENT,1,value);
        g_ecx=msg_read(actor+PC_ACTOR_ID,4);
        msg_write(0x43b2d7,p+PC_RETRY_TIMER,2,FC_RETRY_PERIOD);
        msg_write(0x43b2dd,p+PC_RETRY_ID,4,g_ecx);
        msg_flags(FK_TEST,updated,updated,0);
        g_eax=msg_byte(p,1);
        g_edx=msg_byte(updated,value);
    }
    g_esp+=4;
}

static void inbox_submit(uint32_t site,uint32_t actor,uint32_t command,uint32_t value,uint32_t spill) {
    g_esp-=16;
    MEM32(g_esp)=actor;
    MEM32(g_esp+4)=command;
    MEM32(g_esp+8)=value;
    MEM32(g_esp+12)=spill;
    msg_call(site,FC_ENTRY(fc_guest_message_admit));
    g_esp+=16;
}

static uint16_t retry_timer(unsigned i) {
    return msg_read(pc_retry_slot(i)+PC_RETRY_TIMER,2);
}
static void retry_set(unsigned i,uint16_t value,int renewed) {
    msg_write(renewed?0x43b33a:0x43b32e,pc_retry_slot(i)+PC_RETRY_TIMER,2,value);
}
static uint32_t retry_target(unsigned i) {
    return msg_read(pc_retry_slot(i)+PC_RETRY_ACTOR,4);
}
static int retry_valid(unsigned i,uint32_t actor) {
    uint32_t id=msg_read(actor+PC_ACTOR_ID,4);
    return id==msg_read(pc_retry_slot(i)+PC_RETRY_ID,4);
}
static int retry_submit(void *ctx,unsigned i,uint32_t pending) {
    (void)ctx;
    uint32_t p=pc_retry_slot(i);
    g_ebx=pending; g_edi=i; g_esi=p+PC_RETRY_TIMER;
    g_ecx=retry_target(i);
    g_edx=msg_read(p+PC_MESSAGE_ARGUMENT,1);
    g_eax=msg_read(p+PC_MESSAGE_COMMAND,1);
    msg_flags(FK_TEST,0,0,0);
    inbox_submit(0x43b35b,g_ecx,g_eax,g_edx,0);
    return (uint8_t)g_eax!=0;
}
static void retry_release(unsigned i,int delivered) {
    uint32_t bit=1u<<i;
    uint32_t updated=fc_retire_message(msg_read(PC_RETRY_MASK,4),i);
    msg_write(delivered?0x43b377:0x43b387,PC_RETRY_MASK,4,updated);
    g_ecx=i;
    g_eax=delivered?updated:bit;
    if (delivered) g_edx=bit;
}
void fc_guest_message_service(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_publish_input();
#endif
    MEM32(g_esp-4)=g_ebx;
    uint32_t pending=msg_read(PC_RETRY_MASK,4);
    if (pending) {
        MEM32(g_esp-8)=g_edi;
        MEM32(g_esp-12)=g_esi;
        MEM32(g_esp-16)=g_ebp;
        g_ebp=MEM32(g_esp+4);
        g_esp-=16;
        const FcMessageQueue queue={NULL,retry_timer,retry_set,retry_target,retry_valid,retry_submit,retry_release};
        fc_service_messages(&queue,pending,(uint16_t)g_ebp);
        g_ebp=MEM32(g_esp); g_esi=MEM32(g_esp+4);
        g_edi=MEM32(g_esp+8); g_ebx=MEM32(g_esp+12);
        g_esp+=16;
        msg_flags(FK_EFLAGS,recomp_flags_pack(0,1,0,0),0,1);
    } else msg_flags(FK_TEST,0,0,0);
    g_esp+=4;
}

static uint32_t message_field(uint32_t p,FcMessageSelector key) {
    if (key==FC_SELECT_NUMBER) g_eax=msg_read(p+PC_ACTOR_NUMBER,2);
    else g_eax=msg_read(p+(key==FC_SELECT_GROUP?PC_ACTOR_GROUP:PC_ACTOR_TEAM),1);
    return g_eax;
}
static uint32_t message_identity(uint32_t p) {
    g_eax=msg_read(p+PC_ACTOR_ID,4);
    return g_eax;
}
static uint32_t message_next(uint32_t actor) {
    return msg_read(actor+PC_ACTOR_NEXT,4);
}
static void message_send(void *ctx,uint32_t actor,uint32_t id) {
    g_esi=actor;
    msg_flags(FK_TEST,id,id,0);
    inbox_submit(*(const uint32_t*)ctx,actor,g_ebx,g_edi,1);
}

static void visit_recipients(FcMessageSelector which,uint32_t site,uint32_t first) {
    const FcMessageRoster list={&site,message_field,message_identity,message_next,message_send};
    g_ebp=MEM32(g_esp+20);
    g_ebx=MEM32(g_esp+24);
    g_edi=MEM32(g_esp+28);
    fc_notify_actors(&list,first,which,g_ebp);
    msg_flags(FK_TEST,0,0,0);
}

static void message_select_byte(FcMessageSelector key,uint32_t site) {
    MEM32(g_esp-4)=g_esi;
    uint32_t first=msg_read(PC_ACTOR_HEAD,4);
    if (first) {
        MEM32(g_esp-8)=g_edi;
        MEM32(g_esp-12)=g_ebp;
        MEM32(g_esp-16)=g_ebx;
        g_esp-=16;
        visit_recipients(key,site,first);
        g_ebx=MEM32(g_esp);
        g_ebp=MEM32(g_esp+4);
        g_edi=MEM32(g_esp+8);
        g_esi=MEM32(g_esp+12);
        g_esp+=16;
    } else msg_flags(FK_TEST,0,0,0);
    g_esp+=4;
}
void fc_guest_message_group(void) {
    message_select_byte(FC_SELECT_GROUP,0x43b46f);
}

static void message_special(FcMessageRoute route,uint32_t key,uint32_t payload) {
    uint32_t site,limit;
    recomp_func_t target;
    if (route==FC_SPECIAL_105) {
        target=FC_ENTRY(fc_guest_installend); site=0x43b432; limit=105;
        g_eax=key; g_edx=payload;
    } else if (route==FC_SPECIAL_124) {
        target=FC_ENTRY(fc_guest_retirescript); site=0x43b419; limit=19;
        g_eax=payload; g_ecx=key;
    } else {
        target=FC_ENTRY(fc_guest_set_rule_uses); site=0x43b400; limit=2;
        g_eax=0; g_ecx=payload; g_edx=key;
    }
    msg_flags(FK_CMP,limit,limit,0);
    g_esp-=12;
    MEM32(g_esp)=key;
    MEM32(g_esp+4)=g_ebx;
    MEM32(g_esp+8)=payload;
    msg_call(site,target);
    msg_flags(FK_ADD,g_esp,12,0);
    g_esp+=12;
}

void fc_guest_message_number(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_signal(MEM32(g_esp+4),MEM32(g_esp+8),MEM32(g_esp+12));
#endif
    MEM32(g_esp-4)=g_ebx;
    MEM32(g_esp-8)=g_ebp;
    MEM32(g_esp-12)=g_esi;
    MEM32(g_esp-16)=g_edi;
    g_esp-=16;
    g_ebx=MEM32(g_esp+24);
    FcMessageRoute route=fc_message_route(FC_SELECT_NUMBER,g_ebx);
    if (route==FC_LIST) {
        uint32_t first=msg_read(PC_ACTOR_HEAD,4);
        if (!first) g_eax=g_ebx-126;
        visit_recipients(FC_SELECT_NUMBER,0x43b3e1,first);
    } else message_special(route,MEM32(g_esp+20),MEM32(g_esp+28));
    g_edi=MEM32(g_esp);
    g_esi=MEM32(g_esp+4);
    g_ebp=MEM32(g_esp+8);
    g_ebx=MEM32(g_esp+12);
    g_esp+=20;
}
void fc_guest_message_team(void) {
    message_select_byte(FC_SELECT_TEAM,0x43b4bf);
}
