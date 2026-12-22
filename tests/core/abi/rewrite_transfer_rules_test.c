/* Exercise actual frame accessors against a small observable PC stack.
   No device, generated declarations or runtime headers are needed. */
#include <assert.h>
#include <stdint.h>
#include <string.h>

#define FC_PLAYER_FRAME_H
#define FC_TEST_FRAME_TRACE TEST_TRACE
#define RECOMP_RETADDR UINT32_MAX

static uint32_t g_esp,g_ebx,g_ebp,g_esi,g_edi,g_eax,g_cur_func;
enum { FK_CMP=1, FK_TEST=2, FK_ADD=3 };
#define FK_NARROW(kind,shift) ((kind)*64u+(shift))
static uint32_t flags,left,right,borrow;
static void player_flags(uint32_t kind,uint32_t a,uint32_t b,uint32_t carry) {
    flags=kind;
    left=a;
    right=b;
    borrow=carry;
}
static void player_add(uint32_t a,uint32_t b) {
    player_flags(FK_ADD,a,b,a+b<a);
}
static void player_sub(uint32_t a,uint32_t b) { (void)a; (void)b; assert(0); }
static void player_test(uint32_t a) { (void)a; assert(0); }

/* Stack addresses wrap to the small backing store. Byte lanes use PC
   order, including on hosts with a different native byte order. */
typedef union { uint32_t word; uint16_t half[2]; uint8_t byte[4]; } Cell;
static Cell slots[16];
static unsigned accesses,observations;
static uint32_t addresses[8],widths[8],stack_at_access[8];
static Cell *cell(uint32_t p,unsigned width) {
    assert(accesses<8 && p%width==0);
    stack_at_access[accesses]=g_esp;
    addresses[accesses]=p;
    widths[accesses++]=width;
    return &slots[(p/4)%16];
}
static unsigned lane(uint32_t p,unsigned size) {
    const uint16_t one=1;
    unsigned index=(p%4)/size;
    return *(const unsigned char *)&one ? index : 4/size-1-index;
}
#define MEM32(p) (cell((p),4)->word)
#define MEM16(p) (cell((p),2)->half[lane((p),2)])
#define MEM8(p) (cell((p),1)->byte[lane((p),1)])

#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_service_call.h"
#include "gameplay/actors/rewrite_actor_frame.h"
#include "gameplay/actors/rewrite_setupsvc_frame.h"

static uint32_t reported;
static unsigned stored;
uint32_t fc_actors_trace_operand(uint32_t p,uint32_t value,unsigned width,unsigned write) {
    assert(TEST_TRACE && accesses==1 && !observations);
    assert(addresses[0]==p && widths[0]==width);
    unsigned shift=8*(p%4);
    uint32_t mask=UINT32_MAX>>(32-8*width);
    Cell *slot=&slots[(p/4)%16];
    assert(value==((slot->word>>shift)&mask));
    ++observations;
    reported=value;
    stored=write;
    /* A callback may change the source after the load. The caller must
       return the first sample, ignoring the observer's return value. */
    if (!write) slot->word=0;
    return ~value;
}

static void access_log(uint32_t p,unsigned width,uint32_t value,unsigned write) {
    assert(accesses==1 && addresses[0]==p && widths[0]==width);
    assert(observations==TEST_TRACE);
    if (TEST_TRACE) assert(reported==value && stored==write);
    accesses=observations=0;
}

static void fields(void) {
    static const uint32_t values[]={0,1,0x7f,0x80,0xff,0x100,0x7fff,0x8000,
                                    0xabcdffff,0xcafe80d1,0x80000000,UINT32_MAX};
    for (unsigned w=1;w<=4;w*=2) {
        uint32_t mask=UINT32_MAX>>(32-8*w);
        for (unsigned offset=0;offset<4;offset+=w) {
            uint32_t p=12+offset,shift=offset*8;
            for (unsigned i=0;i<sizeof values/sizeof *values;++i) {
                uint32_t value=values[i],narrow=value&mask;
                slots[3].word=0xc35a4b9d;
                uint32_t expected=(slots[3].word&~(mask<<shift))|(narrow<<shift);
                actor_write(p,value,w);
                access_log(p,w,narrow,1);
                assert(slots[3].word==expected);
                assert(actor_read(p,w)==narrow);
                access_log(p,w,narrow,0);
                assert(slots[3].word==(TEST_TRACE?0:expected));
            }
        }
    }
}

static void registers_and_flags(void) {
    for (uint32_t n=0;n<65536;++n) {
        uint32_t a=0xfedc0000u+n,b=0x12340000u+65535u-n;
        uint32_t x=n%256,y=n/256;
        assert(actor_al(b,a)==b-b%256+x);
        assert(actor_lo(b,a)==0x12340000u+n);
        assert(fc_frame_signed8(a)==(x<128?x:x-256));
        assert(fc_frame_signed16(a)==(n<32768?n:n-65536));
        slots[3].word=a;
        assert(actor_i8(12)==(x<128?x:x-256));
        access_log(12,1,x,0);
        slots[3].word=a;
        assert(actor_i16(12)==(n<32768?n:n-65536));
        access_log(12,2,n,0);

        /* Every byte pair. Unrelated high bits deliberately disagree. */
        fc_frame_cmp8(a,0x12340000u+y);
        assert(flags==64+24 && left==x*0x1000000u && right==y*0x1000000u && borrow==(x<y));
        setup_test8(a,0x12340000u+y);
        assert(flags==128+24 && left==x*0x1000000u && right==y*0x1000000u && !borrow);
        fc_frame_cmp16(a,b);
        assert(flags==64+16 && left==n*65536u && right==(65535u-n)*65536u && borrow==(n<65535u-n));
        fc_frame_test16(a,b);
        assert(flags==128+16 && left==n*65536u && right==(65535u-n)*65536u && !borrow);
        fc_frame_cmp16(a,a%65536);
        assert(!borrow && left==right);
        uint32_t sample=a;
        fc_frame_test_value8(sample++);
        assert(flags==128+24 && left==a<<24 && right==left && !borrow);
        fc_frame_test_value16(sample++);
        assert(flags==128+16 && left==(a+1)<<16 && right==left && !borrow);
        assert(sample==a+2);
        fc_frame_test32(a,b);
        assert(flags==FK_TEST && left==a && right==b && !borrow);
    }
}

static void stack_log(uint32_t sp,unsigned saving) {
    assert(accesses==4 && !observations);
    for (unsigned i=0;i<4;++i) {
        assert(widths[i]==4);
        assert(addresses[i]==sp-4*(saving?i+1:4-i));
    }
    accesses=0;
}
static void saved_frame(uint32_t sp) {
    memset(slots,0x5a,sizeof slots);
    g_esp=sp-28;
    g_ebx=0x12345678;
    g_ebp=0xabcdef98;
    g_esi=0x76543210;
    g_edi=0x01020304;
    actor_save(sp);
    stack_log(sp,1);
    assert(g_esp==sp-28);
    assert(slots[(sp/4)%16].word==0x5a5a5a5a);
    /* A pointer into the saved frame is still a recorded field write. */
    actor_store8(sp-7,0xabcd);
    access_log(sp-7,1,0xcd,1);
    actor_store16(sp-12,0xff001111);
    access_log(sp-12,2,0x1111,1);
    g_ebx=g_ebp=g_esi=g_edi=0;
    fc_frame_restore(sp);
    stack_log(sp,0);
    assert(g_esp==sp-28 && g_ebx==0x12345678 && g_ebp==0xabcdcd98);
    assert(g_esi==0x76541111 && g_edi==0x01020304);
    actor_store(sp-16,0x22222222);
    access_log(sp-16,4,0x22222222,1);
    actor_return(sp);
    stack_log(sp,0);
    assert(g_esp==sp+4 && g_edi==0x22222222);
}

/* A child can source arguments from the same words it overwrites.
   The argument array must snapshot the old values, then push them
   in reverse while leaving the return slot untouched. */
static unsigned invoked;
static void dummy_child(void) { assert(0); }
static void check_call(uint32_t sp,void (*child)(void),uint32_t slot,unsigned count) {
    assert(child==dummy_child && count==3 && slot==sp-16);
    assert(accesses==5 && !observations);
    for (unsigned i=0;i<5;i++) assert(widths[i]==4);
    assert((addresses[0]==sp-4 && addresses[1]==sp-12) ||
           (addresses[0]==sp-12 && addresses[1]==sp-4));
    for (unsigned i=0;i<3;i++) assert(addresses[i+2]==sp-4*(i+1));
    assert(slots[((sp-4)/4)%16].word==0x11);
    assert(slots[((sp-8)/4)%16].word==UINT32_MAX);
    assert(slots[((sp-12)/4)%16].word==0x33);
    assert(slots[(slot/4)%16].word==0x52525252);
    invoked++;
}
static void argument_frame(uint32_t sp) {
    memset(slots,0x52,sizeof slots);
    slots[((sp-4)/4)%16].word=0x33;
    slots[((sp-12)/4)%16].word=0x11;
    accesses=observations=invoked=0;
    unsigned evaluated=0;
    FC_FRAME_INVOKE(check_call,(evaluated++,sp),sp,dummy_child,
                    MEM32(sp-4),UINT32_MAX,MEM32(sp-12));
    assert(invoked==1 && evaluated==1);
    accesses=0;
}

/* Enter the real setup adapter twice. The inner call returns through a
   different stack position and updates an argument of the outer call.
   The observer sees the caller on each side, before caller cleanup. */
enum { ROOT_OWNER=11, OUTER_OWNER=12, INNER_OWNER=13, OUTER_SITE=21, INNER_SITE=22 };
static uint32_t outer_slot;
static unsigned child_events;
void fc_setupsvc_trace_child(uint32_t site,unsigned after) {
    assert(TEST_TRACE && (site==OUTER_SITE || site==INNER_SITE));
    int inner=site==INNER_SITE;
    uint32_t slot=inner?outer_slot-4:outer_slot;
    assert(g_cur_func==(inner?OUTER_OWNER:ROOT_OWNER));
    if (!after) {
        assert(child_events==(inner?1u:0u));
        assert(g_esp==slot+4 && accesses==(inner?4u:3u));
        assert(flags==FK_TEST && left==3 && right==3 && !borrow);
        assert(slots[(slot/4)%16].word==0);
        g_cur_func=99; /* The original owner must already be saved. */
    } else {
        assert(child_events==(inner?2u:3u));
        assert(g_esp==slot+8 && accesses==6);
        assert(flags==FK_CMP && left==2 && right==5 && borrow);
    }
    ++child_events;
}
static void inner_child(void) {
    assert(g_esp==outer_slot-4 && slots[(g_esp/4)%16].word==RECOMP_RETADDR);
    assert(flags==FK_TEST && left==3 && right==3 && !borrow);
    g_cur_func=INNER_OWNER;
    MEM32(g_esp+8)=42;
    player_flags(FK_CMP,2,5,1);
    g_esp+=8;
}
static void outer_child(void) {
    assert(g_esp==outer_slot && slots[(g_esp/4)%16].word==RECOMP_RETADDR);
    assert(flags==FK_TEST && left==3 && right==3 && !borrow);
    assert(slots[((g_esp+4)/4)%16].word==7);
    g_cur_func=OUTER_OWNER;
    setupsvc_call(INNER_SITE,inner_child,g_esp-4,0);
    assert(g_cur_func==OUTER_OWNER && g_esp==outer_slot+4);
    assert(flags==FK_CMP && left==2 && right==5 && borrow);
    g_esp+=4;
}
static void nested_call(uint32_t slot) {
    memset(slots,0,sizeof slots);
    accesses=child_events=0;
    g_cur_func=ROOT_OWNER;
    outer_slot=slot;
    g_esp=slot+16;
    player_flags(FK_TEST,3,3,0);
    SETUPSVC_INVOKE(g_esp,OUTER_SITE,outer_child,7,8,9);
    assert(g_cur_func==ROOT_OWNER && g_esp==slot+20);
    assert(flags==FK_ADD && left==slot+8 && right==12 && borrow==(g_esp<left));
    assert(child_events==4*TEST_TRACE && accesses==6);
    assert(addresses[3]==slot && addresses[4]==slot-4 && addresses[5]==slot+4);
    assert(widths[3]==4 && widths[4]==4 && widths[5]==4);
    assert(slots[((slot+4)/4)%16].word==42);
    accesses=0;
}

/* Returning services capture the owner after entry and resolution. A
   nested indirect call also reports its target after the sentinel store. */
enum { SERVICE_MISS=23, SERVICE_TARGET=31, OBSERVER_OWNER=41 };
static uint32_t service_slot;
static unsigned service_events;
static void service_event(uint32_t site,unsigned after) {
    assert(TEST_TRACE);
    if (site==SERVICE_MISS) {
        assert(service_events++==after && !accesses);
        assert(g_eax==(after?0:77));
    } else if (site==OUTER_SITE && !after) {
        assert(!service_events++ && g_cur_func==ROOT_OWNER);
        assert(accesses==2 && g_esp==service_slot+8);
        g_esp-=4;
        g_cur_func=OUTER_OWNER;
    } else if (site==INNER_SITE) {
        assert(service_events++==(after?3u:1u) && g_esp==service_slot);
        assert(g_cur_func==(after?INNER_OWNER:OUTER_OWNER));
    } else {
        assert(site==OUTER_SITE && after && service_events++==4);
        assert(g_cur_func==OUTER_OWNER && g_esp==service_slot+8 && flags==FK_TEST);
        g_esp+=4;
    }
}
static void service_indirect(uint32_t target) {
    assert(TEST_TRACE && service_events++==2 && target==SERVICE_TARGET);
    assert(accesses==4 && g_cur_func==INNER_OWNER && g_esp==service_slot-4);
    assert(slots[(g_esp/4)%16].word==RECOMP_RETADDR);
    g_cur_func=OBSERVER_OWNER;
}
static const FcServiceTrace service_trace={
    TEST_TRACE?service_event:NULL, TEST_TRACE?service_indirect:NULL
};
static void service_nested(void) {
    assert(g_cur_func==(TEST_TRACE?OBSERVER_OWNER:INNER_OWNER));
    assert(g_esp==service_slot-4 && accesses==4);
    g_cur_func=0;
    g_esp+=4;
    player_flags(FK_TEST,3,3,0);
}
static void service_outer(void) {
    assert(g_cur_func==(TEST_TRACE?OUTER_OWNER:ROOT_OWNER));
    assert(g_esp==service_slot && slots[(g_esp/4)%16].word==RECOMP_RETADDR);
    assert(flags==FK_CMP && accesses==3);
    fc_service_boundary(service_trace,INNER_SITE,0);
    g_cur_func=INNER_OWNER; /* resolver */
    fc_service_resolved(service_trace,INNER_SITE,SERVICE_TARGET,service_nested);
    assert(g_cur_func==INNER_OWNER && g_esp==service_slot);
    g_cur_func=0;
    g_esp+=8;
}
static void service_empty(void) {
    assert(g_esp==service_slot && accesses==1);
    g_esp+=4;
}
static void service_frame(uint32_t sp) {
    const uint32_t args[]={7,8};
    service_slot=sp-(TEST_TRACE?16:12);
    g_cur_func=ROOT_OWNER;
    g_esp=42;
    service_events=accesses=0;
    player_flags(FK_CMP,7,9,0);
    fc_service_cdecl(service_trace,sp,OUTER_SITE,service_outer,args,2);
    assert(service_events==5*TEST_TRACE && accesses==4);
    assert(addresses[0]==sp-4 && addresses[1]==sp-8);
    assert(slots[((sp-4)/4)%16].word==8 && slots[((sp-8)/4)%16].word==7);
    assert(addresses[2]==service_slot && addresses[3]==service_slot-4);
    assert(stack_at_access[2]==addresses[2] && stack_at_access[3]==addresses[3]);
    assert(g_cur_func==(TEST_TRACE?OUTER_OWNER:ROOT_OWNER) && g_esp==sp+4);
    assert(flags==FK_ADD && left==sp-4 && right==8 && borrow==(sp+4<sp-4));

    service_events=accesses=0;
    g_eax=77;
    player_flags(FK_TEST,4,4,0);
    fc_service_boundary(service_trace,SERVICE_MISS,0);
    fc_service_resolved(service_trace,SERVICE_MISS,SERVICE_TARGET,NULL);
    assert(service_events==2*TEST_TRACE && !accesses && !g_eax && g_esp==sp+4);
    service_slot=sp-4;
    fc_service_cdecl((FcServiceTrace){0},sp,OUTER_SITE,service_empty,NULL,0);
    assert(g_esp==sp && flags==FK_TEST && left==4 && right==4 && !borrow);
}

static void short_frames(uint32_t sp) {
    /* The three-register save keeps both the frame and stack pointers. */
    g_ebp=0x5badbeef;
    g_esp=sp;
    g_ebx=101;
    g_esi=202;
    g_edi=303;
    fc_frame_save_ebx_esi_edi(sp);
    assert(g_esp==sp && g_ebp==0x5badbeef && accesses==3);
    for (unsigned i=0;i<3;i++) {
        assert(widths[i]==4 && addresses[i]==sp-4*(i+1));
        assert(slots[(addresses[i]/4)%16].word==101*(i+1));
    }
    fc_frame_return_esi(sp);
    assert(g_esp==sp+4 && g_esi==101 && g_ebp==0x5badbeef);
    assert(accesses==4 && widths[3]==4 && addresses[3]==sp-4);
    accesses=0;
    fc_frame_push(g_esp);
    fc_frame_push(42);
    assert(g_esp==sp-4);
    assert(fc_frame_pop()==42 && g_esp==sp);
    assert(fc_frame_pop()==sp+4 && g_esp==sp+4);
    assert(accesses==4 && addresses[0]==sp && addresses[1]==sp-4 &&
           addresses[2]==sp-4 && addresses[3]==sp);
    accesses=0;

    static const uint32_t args[]={501,502,503,504,505,506,507,508};
    for (unsigned count=0;count<=8;count++) {
        flags=99;
        fc_frame_arguments(sp,count?args:NULL,count);
        assert(g_esp==sp-4*count && flags==99 && accesses==count);
        for (unsigned i=0;i<count;i++) {
            assert(widths[i]==4 && addresses[i]==sp-4*(i+1));
            assert(slots[(addresses[i]/4)%16].word==args[count-i-1]);
        }
        accesses=0;
        fc_frame_drop_words(count);
        assert(g_esp==sp && !accesses);
        if (!count) assert(flags==99);
        else assert(flags==FK_ADD && left==sp-4*count && right==4*count && borrow==(sp<4*count));
        fc_frame_drop_bytes(count);
        assert(g_esp==sp+count && flags==FK_ADD && left==sp && right==count && borrow==(sp+count<sp));
    }
}

int main(void) {
    service_frame(0x1000);
    service_frame(0);
    service_frame(UINT32_MAX-3);
    accesses=0;
    short_frames(0x1000);
    short_frames(8);
    short_frames(UINT32_MAX-3);
    argument_frame(0x1000);
    argument_frame(4);
    nested_call(0x1000);
    nested_call(0);
    nested_call(UINT32_MAX-11);
    fields();
    registers_and_flags();
    saved_frame(44);
    saved_frame(8);
    saved_frame(UINT32_MAX-3);
    return 0;
}
