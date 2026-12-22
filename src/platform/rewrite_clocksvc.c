/* The PC keeps microsecond anchors for the simulation and the unpaused
   clock. Requests use the guest QPC services, even when the returned
   BOOL is false. No host clock, time normalization or tick override. */
#include "core/play_session.h"
#include "rewrite_clocksvc_frame.h"

/* Split counters have two 32-bit halves. Startup wraps the origin every
   2^31 microseconds. The clock advances three ticks per 10,000 microseconds.
   Keep both factors separate in each direction so the intermediate
   binary64 rounding and the tick boundary stay unchanged. */
#define CLK_HIGH_UNIT    0x1p32
#define CLK_SECOND       1000000.0
#define CLK_PERIOD       0x1p31
#define CLK_RECIP_PERIOD (1.0/CLK_PERIOD)
#define CLK_TICK_FACTOR  3.0
#define CLK_SEEK_FACTOR  10000.0
#define CLK_TICK_UNIT    (1.0/CLK_SEEK_FACTOR)
#define CLK_SEEK_UNIT    (1.0/CLK_TICK_FACTOR)

enum {
    CLK_ORIGIN=0x49fe50, CLK_NOW=0x49fe60, CLK_PAUSED=0x49fe68,
    CLK_SCALE=0x49fe70, CLK_RESET=0x49fe78, CLK_REAL_ORIGIN=0x49fe80,
    CLK_REAL_RESET=0x49fe88, CLK_QPF=0x514498, CLK_QPC=0x5144a8
};

void fc_guest_readcounter(void) {
    player_sub(g_esp,8);
    g_eax=g_esp-8;
    g_esp-=12;
    MEM32(g_esp)=g_eax;
    clk_query(0x412f88,CLK_QPC);
    FC_CLOCKSVC_COUNTER(g_esp);

    /* The original widens the unsigned low word in the same eight-byte
       local after preserving the signed high half. */
    g_ecx=MEM32(g_esp);
    uint32_t high=MEM32(g_esp+4);
    MEM32(g_esp)=g_ecx;
    MEM32(g_esp+4)=0;
    double raw=clocksvc_counter(high,g_ecx,CLK_HIGH_UNIT);
    double unit=clk_read(CLK_SCALE);
    clk_write(CLK_NOW,clocksvc_binary64(raw*unit));
    clk_scratch(3);
    player_add(g_esp,8);
    g_esp+=12;
}

void fc_guest_initcounter(void) {
    player_sub(g_esp,16);
    g_eax=g_esp-16;
    clk_put(CLK_REAL_RESET,0);
    g_esp-=20;
    MEM32(g_esp)=g_eax;
    clk_put(CLK_RESET,0);
    clk_query(0x412fec,CLK_QPF);
    FC_CLOCKSVC_FREQUENCY(g_esp);

    g_ecx=MEM32(g_esp);
    MEM32(g_esp+12)=0;
    uint32_t high=MEM32(g_esp+4);
    MEM32(g_esp+8)=g_ecx;
    double rate=clocksvc_counter(high,g_ecx,CLK_HIGH_UNIT);
    double second=CLK_SECOND;
    clk_write(CLK_SCALE,clocksvc_binary64(second/rate));
    clk_scratch(3);
    clk_call(0x413028,FC_ENTRY(fc_guest_readcounter));

    /* Both clocks initially share a timestamp. Preserve all three
       observations and the guest floor argument before integer conversion.
       The period is 2^31 microseconds and negative samples also use floor. */
    double stamp=clk_read(CLK_NOW);
    double periods=clocksvc_binary64(stamp*CLK_RECIP_PERIOD);
    double real=clk_read(CLK_NOW);
    double play=clk_read(CLK_NOW);
    player_sub(g_esp,8);
    g_esp-=8;
    clk_write(CLK_ORIGIN,play);
    clk_write(CLK_REAL_ORIGIN,real);
    memcpy((void *)ADDR(g_esp),&periods,sizeof periods);
    clk_scratch(3);
    clk_call(0x413057,FC_ENTRY(fc_guest_counterfloor));

    double elapsed=clocksvc_binary64(CLK_TOP()*CLK_PERIOD);
    player_add(g_esp,8);
    g_esp+=8;
    CLK_TOP()=clocksvc_binary64(clk_read(CLK_NOW)-elapsed);
    clk_call(0x41306b,FC_ENTRY(fc_guest_trunctoi64));
    player_add(g_esp,16);
    g_esp+=20;
}

void fc_guest_pausecounter(void) {
    clk_call(0x413080,FC_ENTRY(fc_guest_readcounter));
    g_eax=clk_word(CLK_NOW);
    g_ecx=clk_word(CLK_NOW+4);
    clk_put(CLK_PAUSED,g_eax);
    clk_put(CLK_PAUSED+4,g_ecx);
    g_esp+=4;
}

void fc_guest_resumecounter(void) {
    clk_call(0x4130a0,FC_ENTRY(fc_guest_readcounter));
    double stamp=clk_read(CLK_NOW);
    double paused=clocksvc_binary64(stamp-clk_read(CLK_PAUSED));
    clk_write(CLK_ORIGIN,clocksvc_binary64(paused+clk_read(CLK_ORIGIN)));
    clk_scratch(1);
    g_esp+=4;
}

/* _ftol is a separate CRT routine and also the tail of both clocks.
   Preserve the caller's return word and the saved control-word pair.
   OR AH,0x0c forces truncation for this one conversion and sets the
   narrow logical flags regardless of the result. */
static void clk_cast(void) {
    uint32_t frame=g_esp;
    uint16_t old=g_fpu_cw;
    uint16_t chop=(uint16_t)(old|0x0c00u);
    MEM32(frame-4)=g_ebp;
    MEM16(frame-6)=old;
    uint32_t high=(uint32_t)(chop>>8)<<24;
    player_flags(FK_NARROW(FK_TEST,24),high,high,0);
    MEM16(frame-8)=chop;
    g_fpu_cw=chop;
    int64_t shadow=g_st_i64[0];
    uint64_t bits=(uint64_t)clocksvc_chop(clk_pop(),shadow);
    memcpy((void *)ADDR(frame-16),&bits,sizeof bits);
    g_fpu_cw=old;
    g_eax=(uint32_t)bits;
    g_edx=(uint32_t)(bits>>32);
    g_esp=frame+4;
}
void fc_guest_trunctoi64(void) {
    clk_cast();
}

static void clk_ticks(uint32_t site,uint32_t origin) {
    clk_call(site,FC_ENTRY(fc_guest_readcounter));
    double stamp=clk_read(CLK_NOW);
    double elapsed=clocksvc_binary64(stamp-clk_read(origin));
    double factor=CLK_TICK_FACTOR;
    double unit=CLK_TICK_UNIT;
    clk_push(clocksvc_product(elapsed,factor,unit));
#ifdef FC_CLOCKSVC_CAST_TRANSFER
    FC_CLOCKSVC_CAST_TRANSFER(site==0x4130c0?0x4130dd:0x41310d);
#endif
    clk_cast();
}
void fc_guest_playticks(void) {
    clk_ticks(0x4130c0,CLK_ORIGIN);
}
void fc_guest_realticks(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_clock();
#endif
    clk_ticks(0x4130f0,CLK_REAL_ORIGIN);
}

void fc_guest_seekcounter(void) {
    clk_call(0x413120,FC_ENTRY(fc_guest_readcounter));
    int32_t ticks=(int32_t)MEM32(g_esp+4);
    double factor=CLK_SEEK_FACTOR;
    double unit=CLK_SEEK_UNIT;
    double elapsed=clocksvc_product((double)ticks,factor,unit);
    clk_write(CLK_ORIGIN,clocksvc_binary64(clk_read(CLK_NOW)-elapsed));
    clk_scratch(1);
    g_esp+=4;
}
