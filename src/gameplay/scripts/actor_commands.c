/* Actor command bridge. The list walk and ownership policy operate on a
 * live inbox. This file maps fields and maintains the saved guest frame,
 * including register residues visible at each compactor and method call. */
#include "native_commands.h"
#include "gameplay/actors/native_actor_selection.h"
#include "gameplay/combat/native_health.h"
#include "native_messages.h"
#include "rewrite_message_guest.h"

enum {
    SLOT=16, CURSOR=20, MESSAGE=24, INDEX=28, PACKET=32, FRAME=44
};

static void byte_compare(uint32_t value,uint32_t expected) {
    value=(uint8_t)value;
    msg_flags(FK_NARROW(FK_CMP,24),value<<24,expected<<24,value<expected);
}
static uint32_t command_byte(uint32_t word,uint8_t v) {
    return (word&~255u)|v;
}

static void command_call(uint32_t site,recomp_func_t fn,unsigned argc,uint32_t a,uint32_t b,uint32_t c) {
    const uint32_t args[]={a,b,c};
    for (unsigned i=argc;i;i--) {
        g_esp-=4;
        MEM32(g_esp)=args[i-1];
    }
    msg_call(site,fn);
    msg_flags(FK_ADD,g_esp,argc*4,0);
    g_esp+=argc*4;
}

/* Method 14 takes a three-word object on the live stack. Its fourth
 * argument and the two outside words are zero. Byte seven of the packet
 * belongs to the old stack contents and must survive the field stores. */
static void damage_call(void) {
    uint16_t amount=(uint16_t)g_eax;
    MEM16(g_esp+PACKET+PC_IMPACT_AMOUNT)=amount;
    msg_flags(FK_NARROW(FK_CMP,16),(uint32_t)amount<<16,0,0);
    if (!fc_command_hits(amount)) return;
    g_ecx=g_esp+PACKET;
    g_esp-=16;
    MEM32(g_esp)=FC_HIT_IMPACT;
    MEM32(g_esp+4)=g_esi;
    MEM32(g_esp+8)=g_ecx;
    MEM32(g_esp+12)=0;
    uint32_t caller=g_cur_func;
    uint32_t method=msg_read(g_esi+PC_ACTOR_METHOD,4);
    RECOMP_ICALL_TRACE(method);
    recomp_func_t handler=RECOMP_RESOLVE_SITE(method);
    if (handler) {
        g_esp-=4;
        MEM32(g_esp)=RECOMP_RETADDR;
        handler();
        g_cur_func=caller;
    } else g_eax=0;
    msg_flags(FK_ADD,g_esp,16,0);
    g_esp+=16;
}

static void prepare_damage(uint8_t v) {
    uint32_t p=g_esi+PC_ACTOR_FLAGS;
    g_ecx=fc_command_flags(FC_CMD_DAMAGE,msg_read(p,4),v);
    msg_write(0,p,4,g_ecx);
    MEM32(g_esp+PACKET)=0;
    MEM8(g_esp+PACKET+PC_IMPACT_KIND)=1;
    MEM32(g_esp+PACKET+PC_PACKET_SOURCE)=0;
    uint16_t hp=0;
    if (fc_command_reads_health(v)) {
        hp=msg_read(g_esi+PC_ACTOR_HEALTH,2);
        g_ecx=~(uint32_t)(int32_t)(int16_t)hp;
    }
    g_eax=fc_command_damage(hp,v);
    damage_call();
}

/* Command 56 uses the original class for the whole walk and leaves the
 * player proxy alone. Command 65 writes one raw value in apply_command. */
static void set_scaled_health(uint8_t v) {
    uint8_t cls=msg_read(g_esi+PC_ACTOR_CLASS,1);
    g_ecx=command_byte(g_ecx,cls);
    g_eax=fc_command_scaled_health(v);
    msg_write(0,g_esi+PC_ACTOR_HEALTH,2,g_eax);
    unsigned links=fc_command_links(cls,FC_CMD_HEALTH_100).count;
    for (unsigned i=0;i<links;i++) {
        g_ecx=msg_read(g_esi+PC_ACTOR_PARTS+4*i,4);
        if (g_ecx) msg_write(0,g_ecx+PC_ACTOR_HEALTH,2,g_eax);
    }
    if (!links) byte_compare(cls,FC_CLASS_SQUAD);
    else if (links==1) msg_flags(FK_CMP,g_ecx,0,0);
    else {
        g_edi=0;
        msg_flags(FK_DEC,1,1,0);
    }
}

static void write_route(uint32_t actor) {
    msg_write(0,actor+PC_ACTOR_ROUTE_FIRST,1,0);
    msg_write(0,actor+PC_ACTOR_ROUTE_SECOND,1,g_ebx);
}

/* A continuation can enter after the actor was written, after the next
 * pointer was read into ECX, or with a visibility result ready in EAX. */
enum PartPosition { WRITE_COMMAND_OWNER, SELECT_LINK, APPLY_LINK, FINISH_FLAG };

static void write_command_owner(int route) {
    if (route) {
        g_eax=command_byte(g_eax,msg_read(g_esi+PC_ACTOR_CLASS,1));
        g_edx=0;
        write_route(g_esi);
    } else {
        msg_write(0,g_esi+PC_ACTOR_FLAGS,4,g_eax);
        g_eax=command_byte(g_eax,msg_read(g_esi+PC_ACTOR_CLASS,1));
    }
}

/* Route keeps its slot pointer and index in EBP and EDI. Visibility
 * uses EDI and EDX, carrying the index from the inbox scan. */
static int select_command_link(FcActorCommand cmd,int first) {
    FcCommandLinks links=fc_command_links((uint8_t)g_eax,cmd);
    int route=cmd==FC_CMD_ROUTE;
    if (first) {
        if (!links.count) {
            byte_compare(g_eax,FC_CLASS_SQUAD);
            return 0;
        }
        g_ebp=g_esi+PC_ACTOR_PARTS;
        g_edi=route?0:g_ebp;
    }
    uint32_t slot=route?g_ebp:g_edi;
    if (links.player_proxy) slot=g_esi+PC_ACTOR_PROXY;
    g_ecx=msg_read(slot,4);
    g_eax=0;
    return 1;
}

static int advance_squad_slot(int route) {
    /* Route and visibility check the live class after every slot,
     * including empty slots. Only a squad continues to the next part. */
    g_eax=command_byte(g_eax,msg_read(g_esi+PC_ACTOR_CLASS,1));
    if ((uint8_t)g_eax!=FC_CLASS_SQUAD) {
        byte_compare(g_eax,FC_CLASS_SQUAD);
        return 0;
    }
    if (route) {g_edi++;g_ebp+=4;}
    else {g_edx++;g_edi+=4;}
    uint32_t done=route?g_edi:g_edx;
    if (done<FC_COMMAND_PART_LIMIT) return 1;
    msg_flags(FK_CMP,done,FC_COMMAND_PART_LIMIT,done<FC_COMMAND_PART_LIMIT);
    return 0;
}

static void linked_command(FcActorCommand cmd,enum PartPosition start) {
    int route=cmd==FC_CMD_ROUTE;
    if (start==WRITE_COMMAND_OWNER) write_command_owner(route);
    do {
        if (start==WRITE_COMMAND_OWNER || start==SELECT_LINK) {
            if (!select_command_link(cmd,start==WRITE_COMMAND_OWNER)) return;
        }
        if (start==FINISH_FLAG) {
            msg_write(0,g_ecx+PC_ACTOR_FLAGS,4,g_eax);
        } else if (g_ecx) {
            if (route) write_route(g_ecx);
            else {
                uint32_t flags=g_ecx+PC_ACTOR_FLAGS;
                g_eax=fc_command_flags(cmd,msg_read(flags,4),g_ebx);
                msg_write(0,flags,4,g_eax);
            }
        }
        start=SELECT_LINK;
    } while (advance_squad_slot(route));
}

static void set_channel(uint8_t v) {
    uint32_t p=g_esi+PC_ACTOR_FLAGS;
    uint32_t original=msg_read(p,4);
    msg_flags(FK_TEST,original,FC_ACTOR_CHANNEL_ACTIVE,0);
    if (original&FC_ACTOR_CHANNEL_ACTIVE) {
        g_edx=(uint32_t)(int32_t)(int8_t)msg_read(g_esi+PC_ACTOR_CHANNEL_HANDLE,1);
        g_eax=msg_read(g_esi+PC_ACTOR_ID,4);
        command_call(0x43a9fc,FC_ENTRY(fc_guest_channelstop),2,g_eax,g_edx,0);
        uint32_t now=msg_read(p,4);
        g_eax=fc_command_flags(FC_CMD_CHANNEL,now,v);
        msg_flags(FK_TEST,now,~(uint32_t)FC_ACTOR_CHANNEL_ACTIVE,0);
        msg_write(0,p,4,g_eax);
    }
    msg_write(0,g_esi+PC_ACTOR_CHANNEL,1,v);
}

static void expire_actor(uint8_t v) {
    uint32_t p=g_esi+PC_ACTOR_FLAGS;
    g_edx=fc_command_flags(FC_CMD_RETIRE,msg_read(p,4),0);
    msg_write(0,p,4,g_edx);
    g_eax=g_edx;
    if (v==1) {
        g_eax=fc_command_flags(FC_CMD_RETIRE,g_edx,v);
        msg_write(0,p,4,g_eax);
        msg_flags(FK_TEST,g_eax,g_eax,0);
    } else msg_flags(FK_CMP,v,1,v<1);
    command_call(0x43aa93,FC_ENTRY(fc_guest_retireactor),1,g_esi,0,0);
}

static void apply_command(FcActorCommand cmd,uint8_t v) {
    uint32_t actor=g_esi,flags=actor+PC_ACTOR_FLAGS;
    switch (cmd) {
    case FC_CMD_HEALTH_100:set_scaled_health(v);break;
    case FC_CMD_CHANNEL:set_channel(v);break;
    case FC_CMD_CONTACT_DAMAGE:msg_write(0,actor+PC_ACTOR_CONTACT_DAMAGE,2,v);break;
    case FC_CMD_DAMAGE:prepare_damage(v);break;
    case FC_CMD_RETIRE:expire_actor(v);break;
    case FC_CMD_BYTE_35:msg_write(0,actor+PC_ACTOR_BYTE_35,1,v);break;
    case FC_CMD_GUARD: case FC_CMD_FLAG_17: {
        uint32_t before=msg_read(flags,4);
        g_eax=fc_command_flags(cmd,before,v);
        msg_write(0,flags,4,g_eax);
        if (v) msg_flags(FK_TEST,g_eax,g_eax,0);
        else msg_flags(FK_TEST,before,fc_command_flags(cmd,UINT32_MAX,0),0);
        break;
    }
    case FC_CMD_HEALTH:msg_write(0,actor+PC_ACTOR_HEALTH,2,v);break;
    case FC_CMD_GROUP:msg_write(0,actor+PC_ACTOR_GROUP,1,v);break;
    case FC_CMD_TEAM:msg_write(0,actor+PC_ACTOR_TEAM,1,v);break;
    case FC_CMD_ROUTE:linked_command(cmd,WRITE_COMMAND_OWNER);break;
    case FC_CMD_REQUEST: case FC_CMD_CANCEL:
        command_call(0x43abd7,FC_ENTRY(fc_guest_effectnotify),3,g_eax,actor,v);
        break;
    case FC_CMD_FLAG_4: {
        uint32_t before=msg_read(flags,4);
        g_eax=fc_command_flags(cmd,before,v);
        msg_write(0,flags,4,g_eax);
        uint32_t left=(v?before:g_eax)<<24;
        msg_flags(FK_NARROW(FK_TEST,24),left,v?0xfb000000:left,0);
        break;
    }
    case FC_CMD_VISIBILITY:
        g_eax=fc_command_flags(cmd,msg_read(flags,4),v);
        linked_command(cmd,WRITE_COMMAND_OWNER);
        break;
    }
}

static int begin_actor(void) {
    g_esi=msg_read(MEM32(g_esp+CURSOR),4);
    if (!fc_active_identity(msg_read(g_esi+PC_ACTOR_ID,4))) return 0;
    MEM32(g_esp+SLOT)=0;
    g_ecx=pc_inbox_slot(g_esi,0);
    g_eax=msg_read(g_ecx,1);
    if (!g_eax) return 0;
    g_ebp=g_ecx;
    MEM32(g_esp+MESSAGE)=g_ebp;
    return 1;
}
static int next_actor(void) {
    g_ecx=msg_read(PC_ACTIVE_COUNT,4);
    g_eax=++MEM32(g_esp+INDEX);
    MEM32(g_esp+CURSOR)+=4;
    return (int32_t)g_eax<(int32_t)g_ecx;
}
static uint8_t current_command(void) {
    return (uint8_t)g_eax;
}
static uint8_t command_argument(void) {
    g_edi=g_eax-FC_CMD_HEALTH_100;
    g_ebx=msg_read(g_ebp+PC_MESSAGE_ARGUMENT,1);
    if (g_edi<=45) {
        g_ecx=g_edi<=13?g_edi:g_eax>=FC_CMD_REQUEST?14:15;
        msg_flags(FK_TEST,0,0,0);
    }
    return (uint8_t)g_ebx;
}
static void compact_command(void) {
    g_edx=MEM32(g_esp+SLOT);
    command_call(0x43ac6d,FC_ENTRY(fc_guest_remove_pair),2,g_esi,g_edx,0);
    g_ebp=MEM32(g_esp+MESSAGE);
    g_edx=0;
}
static void keep_command(void) {
    g_ecx=++MEM32(g_esp+SLOT);
    g_ebp+=PC_MESSAGE_BYTES;
    MEM32(g_esp+MESSAGE)=g_ebp;
}
static int has_more(void) {
    if (MEM32(g_esp+SLOT)>=FC_INBOX_SIZE) return 0;
    g_eax=msg_read(g_ebp+PC_MESSAGE_COMMAND,1);
    return g_eax!=0;
}

static void process(FcCommandStep start) {
    static const FcCommandPass pass={
        begin_actor,next_actor,current_command,command_argument,
        apply_command,compact_command,keep_command,has_more
    };
    fc_process_commands(&pass,start);
    g_ebx=MEM32(g_esp);
    g_ebp=MEM32(g_esp+4);
    g_esi=MEM32(g_esp+8);
    g_edi=MEM32(g_esp+12);
    msg_flags(FK_ADD,g_esp+16,28,0);
    g_esp+=FRAME+4;
}

void fc_guest_process_commands(void) {
    g_eax=msg_read(PC_ACTIVE_COUNT,4);
    g_edx=0;
    MEM32(g_esp-16)=0;
    if ((int32_t)g_eax<=0) {
        msg_flags(FK_ADD,g_esp-28,28,0);
        g_esp+=4;
        return;
    }
    g_esp-=FRAME;
    MEM32(g_esp)=g_ebx;
    MEM32(g_esp+4)=g_ebp;
    MEM32(g_esp+8)=g_esi;
    MEM32(g_esp+12)=g_edi;
    MEM32(g_esp+CURSOR)=PC_ACTIVE_SLOTS;
    process(FC_SCAN_ACTOR);
}

/* A saved continuation already owns its frame. Complete the interrupted
 * operation once, then return to the same scan that callers normally use. */
#define COMMAND_STEP(name,step) \
    void fc_guest_resume_command_##name(void) { process(FC_SCAN_##step); }
COMMAND_STEP(actor,ACTOR)
COMMAND_STEP(dispatch,PROCESS)
COMMAND_STEP(retire,REMOVE)
COMMAND_STEP(skip,RETAIN)
COMMAND_STEP(advance,MORE)
COMMAND_STEP(next,NEXT)

#define COMMAND_ENTRY(name,action) \
    void fc_guest_resume_command_##name(void) { action; process(FC_SCAN_REMOVE); }
#define COMMAND_APPLY(name,cmd) COMMAND_ENTRY(name,apply_command(FC_CMD_##cmd,g_ebx))
COMMAND_APPLY(identity,CHANNEL)
COMMAND_APPLY(field26,CONTACT_DAMAGE)
COMMAND_APPLY(damage,DAMAGE)
COMMAND_ENTRY(apply,damage_call())
COMMAND_APPLY(expire,RETIRE)
COMMAND_APPLY(field35,BYTE_35)
COMMAND_APPLY(protection,GUARD)
COMMAND_APPLY(toggle,FLAG_17)
COMMAND_APPLY(health,HEALTH_100)
COMMAND_APPLY(short_health,HEALTH)
COMMAND_APPLY(group,GROUP)
COMMAND_APPLY(team,TEAM)
COMMAND_APPLY(route,ROUTE)
COMMAND_ENTRY(route_part,linked_command(FC_CMD_ROUTE,SELECT_LINK))
COMMAND_ENTRY(route_apply,linked_command(FC_CMD_ROUTE,APPLY_LINK))
COMMAND_ENTRY(request,apply_command((FcActorCommand)g_eax,g_ebx))
COMMAND_APPLY(bit_two,FLAG_4)
COMMAND_APPLY(bit_five,VISIBILITY)
COMMAND_ENTRY(publish,linked_command(FC_CMD_VISIBILITY,WRITE_COMMAND_OWNER))
COMMAND_ENTRY(flag_part,linked_command(FC_CMD_VISIBILITY,SELECT_LINK))
COMMAND_ENTRY(flag_link,linked_command(FC_CMD_VISIBILITY,APPLY_LINK))
COMMAND_ENTRY(flag_write,linked_command(FC_CMD_VISIBILITY,FINISH_FLAG))
