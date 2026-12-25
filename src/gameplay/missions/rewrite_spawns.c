/* PC registry and calling convention for the original actor constructor.
 * Keep live guest operands here. All admission and cadence decisions are
 * made by the portable rules in native_spawns.c. */
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "native_spawns.h"
#include "rewrite_spawns.h"
#include "gameplay/actors/rewrite_actor_order.h"

enum { BY_ID=0x44f2a6, BY_GROUP=0x44f38a,
       FIRST=0x44f3e5, SECOND=0x44f401, PERIODIC=0x44f44b };
typedef struct {
    uint32_t sp,table,head,selector,elapsed;
    FcSpawnSelection which;
} SpawnFrame;

static uint32_t field(uint32_t p,unsigned width) {
    uint32_t result=width==4?MEM32(p):width==2?MEM16(p):MEM8(p);
    return result;
}
static void flags(uint32_t kind,uint32_t a,uint32_t b,uint32_t carry) {
    g_flag_k=kind; g_flag_a=a; g_flag_b=b; g_flag_cf=carry;
}
static uint32_t low(uint32_t upper,uint16_t value) {
    return (upper&0xffff0000u)|value;
}
static uint32_t address(const SpawnFrame *f,FcSpawnField k) {
    static const uint8_t offsets[]={
        [FC_SPAWN_LIMIT]=PC_ORDER_LIMIT, [FC_SPAWN_LIVE]=PC_ORDER_LIVE,
        [FC_SPAWN_REMAINING]=PC_ORDER_REMAINING,
        [FC_SPAWN_TIME]=PC_ORDER_TIME, [FC_SPAWN_PERIOD]=PC_ORDER_PERIOD,
        [FC_SPAWN_FLAGS]=PC_ORDER_FLAGS, [FC_SPAWN_LOW_FLAGS]=PC_ORDER_FLAGS,
        [FC_SPAWN_FIRST_QUEUE]=PC_ORDER_FLAGS, [FC_SPAWN_SECOND_QUEUE]=PC_ORDER_FLAGS
    };
    return f->head+offsets[k];
}
static uint16_t read_field(void *context,FcSpawnField k) {
    SpawnFrame *f=context;
    uint16_t value=field(address(f,k),k==FC_SPAWN_LOW_FLAGS?1:2);
    if (f->which!=FC_SERVICE_ALL) return value;
    if (k==FC_SPAWN_FIRST_QUEUE || k==FC_SPAWN_SECOND_QUEUE) {
        /* Only the low word is loaded. Preserve the high bits of the
         * preceding callback result when forming the flag operands. */
        unsigned shift=k==FC_SPAWN_FIRST_QUEUE?FC_QUEUE_FIRST_SHIFT:FC_QUEUE_SECOND_SHIFT;
        uint32_t v=low(g_eax,value);
        uint32_t sign=(0u-(v>>31))<<(32-shift);
        uint32_t sample=sign|(v>>shift);
        flags(FK_TEST,sample,FC_QUEUE_MASK,0);
        g_eax=sample&FC_QUEUE_MASK;
    } else if (k==FC_SPAWN_LIVE) {
        g_ecx=low(g_ecx,value);
    } else if (k==FC_SPAWN_LIMIT) {
        g_flag_cf=(uint16_t)g_ecx<value;
    } else if (k==FC_SPAWN_REMAINING) {
        g_flag_cf=0;
    } else if (k==FC_SPAWN_TIME) {
        g_edx=low(g_edx,f->elapsed);
        g_eax=low(g_eax,value);
    }
    return value;
}
static void publish(void *context,FcSpawnField k,uint16_t value) {
    uint32_t p=address(context,k);
    if (k==FC_SPAWN_LOW_FLAGS) MEM8(p)=(uint8_t)value;
    else MEM16(p)=value;
}

void fc_guest_spawn_apply(void) {
    uint32_t sp=g_esp;
    uint32_t node=MEM32(sp+4),method=MEM32(sp+8),value=MEM32(sp+12);
    MEM32(sp-4)=g_esi;
    SpawnFrame f={.sp=sp,.head=field(node+PC_ORDER_DESCRIPTOR,4)};
    const FcSpawnRecord r={&f,read_field,publish,NULL};
    FcSpawnAdmission a=fc_spawn_apply(&r,method,value);
    g_eax=f.head;
    switch(a.status) {
    case FC_SPAWN_INHIBIT: {
        uint32_t result=((uint32_t)a.flags|1)<<24;
        g_ecx=0;
        flags(FK_NARROW(FK_TEST,24),result,result,0);
        break;
    }
    case FC_SPAWN_UNCHANGED:
        g_ecx=low(value,a.flags);
        flags(FK_NARROW(FK_TEST,24),g_ecx<<24,1u<<24,0);
        break;
    case FC_SPAWN_ENABLE:
        g_ecx=low(value,a.flags)&~1u;
        flags(FK_TEST,low(value,a.flags),~1u,0);
        break;
    case FC_SPAWN_FULL:
        g_ecx=a.live;
        flags(FK_NARROW(FK_CMP,16),g_ecx<<16,(uint32_t)a.limit<<16,a.live<a.limit);
        break;
    case FC_SPAWN_EXHAUSTED:
        g_ecx=a.live;
        flags(FK_NARROW(FK_CMP,16),0,0,0);
        break;
    case FC_SPAWN_QUEUED: {
        int first=a.queue==FC_QUEUE_FIRST;
        g_ecx=first?a.increment:a.increment<<FC_QUEUE_SECOND_SHIFT;
        g_edx=first?a.increment<<FC_QUEUE_FIRST_SHIFT:a.packed;
        uint32_t merged=a.packed|(first?(g_esi&0xffff0000u):0);
        flags(FK_TEST,merged,merged,0);
        break;
    }
    case FC_SPAWN_UNKNOWN:
        g_ecx=method-FC_SPAWN_REQUEST;
        flags(FK_DEC,method-FC_SPAWN_SET_ENABLED,1,method<FC_SPAWN_SET_ENABLED);
        break;
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static void invoke(uint32_t site,int admission) {
    uint32_t owner=g_cur_func;
    (void)site;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    if (admission) FC_ENTRY(fc_guest_spawn_apply)();
    else FC_ENTRY(fc_guest_requestactor)();
    g_cur_func=owner;
    uint32_t bytes=admission?12:8;
    flags(FK_ADD,g_esp,bytes,g_esp+bytes<g_esp);
    g_esp+=bytes;
}

static void attempt(void *context,FcSpawnSource source,uint16_t left,uint16_t period,uint16_t time) {
    SpawnFrame *f=context;
    if (source==FC_PERIODIC) {
        uint32_t limit=(uint32_t)period+time;
        g_ecx=low(g_ecx,limit);
        flags(FK_NARROW(FK_ADD,16),(uint32_t)period<<16,(uint32_t)time<<16,limit>UINT16_MAX);
    } else g_ebx=left;
    g_esp=f->sp-28;
    MEM32(g_esp+4)=source!=FC_QUEUE_SECOND;
    MEM32(g_esp)=g_edi;
    invoke(source==FC_PERIODIC?PERIODIC:source==FC_QUEUE_FIRST?FIRST:SECOND,0);
    if (source!=FC_PERIODIC) {
        flags(FK_DEC,left,1,g_flag_cf);
        g_ebx=left-1;
    }
}
static uint32_t select_slot(void *context,uint32_t index) {
    SpawnFrame *f=context;
    uint32_t p=f->table+4+4*index;
    uint32_t node=field(p,4);
    f->head=field(node+PC_ORDER_DESCRIPTOR,4);
    if (f->which==FC_SERVICE_ALL) {
        g_edi=node;
        g_esi=f->head;
        g_ebp=p+4;
        return 0;
    }
    uint32_t object=field(f->head+PC_ORDER_TEMPLATE,4);
    g_eax=node;
    if (f->which==FC_LOOKUP_ID) {
        uint32_t id=field(object,4);
        g_ecx=p+4;
        g_edi=object;
        flags(FK_CMP,id,f->selector,id<f->selector);
        return id;
    }
    g_esi=p+4;
    g_edx=object;
    g_ecx=field(object+PC_ORDER_KIND,1);
    flags(FK_CMP,g_ecx,f->selector,g_ecx<f->selector);
    return g_ecx;
}
static void admit(void *context) {
    SpawnFrame *f=context;
    int by_id=f->which==FC_LOOKUP_ID;
    if (by_id) {g_ecx=MEM32(f->sp+12);g_edx=MEM32(f->sp+8);}
    g_esp=f->sp-(by_id?20:32);
    MEM32(g_esp+8)=by_id?g_ecx:g_ebx;
    MEM32(g_esp+4)=by_id?g_edx:g_ebp;
    MEM32(g_esp)=g_eax;
    invoke(by_id?BY_ID:BY_GROUP,1);
}
static void finish(void *context,uint32_t remaining) {
    SpawnFrame *f=context;
    if (f->which==FC_LOOKUP_ID) {
        g_edx=remaining;
        flags(FK_TEST,remaining,remaining,0);
    } else {
        MEM32(f->sp-4)=remaining;
        g_eax=remaining;
        flags(FK_DEC,remaining+1,1,g_flag_cf);
    }
}

static void visit(FcSpawnSelection which) {
    uint32_t sp=g_esp;
    SpawnFrame f={.sp=sp,.which=which};
    int by_id=which==FC_LOOKUP_ID,service=which==FC_SERVICE_ALL;
    if (!by_id) MEM32(sp-4)=g_ecx;
    f.table=field(PC_ORDER_TABLE,4);
    if (by_id) MEM32(sp-4)=g_esi;
    MEM32(sp-8)=by_id?g_edi:service?g_ebp:g_esi;
    uint32_t count=field(f.table,4);
    flags(FK_TEST,count,count,0);
    if (by_id) {
        g_eax=f.table;
        g_ecx=f.table+4;
        g_edx=count;
    } else g_eax=count;
    if (count && count<=INT32_MAX) {
        f.selector=MEM32(sp+4);
        if (by_id) g_esi=f.selector;
        else {
            MEM32(sp-12)=g_edi;
            MEM32(sp-16)=service?g_esi:g_ebp;
            MEM32(sp-20)=g_ebx;
            MEM32(sp-4)=count;
            if (service) f.elapsed=(uint16_t)f.selector;
            else {g_edi=f.selector;g_ebp=MEM32(sp+8);g_ebx=MEM32(sp+12);}
        }
        const FcSpawnRegistry list={&f,count,select_slot,admit,finish,{&f,read_field,publish,attempt}};
        fc_spawn_visit(&list,which,f.selector);
        if (!by_id) {
            g_ebx=MEM32(sp-20);
            if (service) g_esi=MEM32(sp-16);
            else g_ebp=MEM32(sp-16);
            g_edi=MEM32(sp-12);
        }
    }
    if (by_id) {g_edi=MEM32(sp-8);g_esi=MEM32(sp-4);}
    else {
        if (service) g_ebp=MEM32(sp-8);
        else g_esi=MEM32(sp-8);
        g_ecx=MEM32(sp-4);
    }
    g_esp=sp+4;
}

void fc_guest_spawn_id(void) {visit(FC_LOOKUP_ID);}
void fc_guest_spawn_group(void) {visit(FC_LOOKUP_GROUP);}
void fc_guest_spawn_service(void) {visit(FC_SERVICE_ALL);}
