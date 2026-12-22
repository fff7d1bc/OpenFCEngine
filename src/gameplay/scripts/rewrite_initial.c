/* Guest variable banks and random-call boundaries for script startup. */
#include "native_initial.h"
#include "rewrite_message_guest.h"
#include "gameplay/rewrite_session_layout.h"

static const uint32_t mission_banks[]={
    [FC_INITIAL_GLOBAL]=PC_SESSION, [FC_INITIAL_SAMPLE]=PC_SCRIPT_SAMPLES,
    [FC_INITIAL_USER]=PC_SCRIPT_USERS, [FC_INITIAL_TIMER]=PC_SCRIPT_TIMERS
};

static uint32_t mission_draw(unsigned ordinal) {
    static const uint32_t sites[]={0x457411,0x457427,0x45743d,0x457453,0x45746b};
    msg_call(sites[ordinal<4?ordinal:4],FC_ENTRY(fc_guest_rng_draw_primary));
    return g_eax;
}

static void mission_set(FcInitialBank bank,unsigned index,uint32_t value) {
    uint32_t array=msg_read(mission_banks[bank],4);
    msg_write(0,array+index*4,4,value);
    if (bank==FC_INITIAL_GLOBAL || bank==FC_INITIAL_SAMPLE) {
        g_eax=array;
        g_ecx=1000;
        g_edx=value;
        if (bank==FC_INITIAL_SAMPLE) {
            g_esi=(index+1)*4;
            msg_flags(FK_CMP,g_esi,128,g_esi<128);
        } else {
            if (index==9) g_esi=0;
            msg_flags(FK_TEST,0,0,0);
        }
    } else if (bank==FC_INITIAL_USER) g_ecx=array;
    else g_edx=array;
}

static void bind_variables(void) {
    g_eax=128;
    msg_flags(FK_CMP,128,128,0);
    msg_call(0x4574c1,FC_ENTRY(fc_guest_mission_bind));
}

static void script_inhibit(uint8_t value) {
    msg_write(0,0x4a3e58,1,value);
}

void fc_guest_mission_initialize(void) {
    const FcMissionStartup init={mission_draw,mission_set,bind_variables,script_inhibit};
    g_esp-=4;
    MEM32(g_esp)=g_esi;
    fc_initialize_mission(&init);
    g_esi=MEM32(g_esp);
    g_esp+=8;
}

void fc_guest_mission_bind(void) {
    /* Bind addresses, so reference 0 sees the advancing clock and a script
       can start the end countdown by assigning to reference 2. */
    static const uint32_t links[]={PC_MISSION_CLOCK,0x511f5c,PC_MISSION_COUNTDOWN,PC_PENDING_SOUND};
    uint32_t *const outputs[]={&g_eax,&g_ecx,&g_edx,&g_eax};
    for (unsigned i=0;i<4;i++) {
        uint32_t array=msg_read(mission_banks[FC_INITIAL_GLOBAL],4);
        msg_write(0,array+PC_SESSION_REFERENCES+4*i,4,links[i]);
        *outputs[i]=array;
    }
    g_esp+=4;
}

void fc_guest_mission_stop(void) {
    script_inhibit(1);
    g_esp+=4;
}
