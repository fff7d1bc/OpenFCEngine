/* Replayable mission lifecycle. All arguments, linked records, clock values
   and stack slots belong to the game. Keep frame-relative saves accessible
   across resource callbacks and independently dispatched continuations. */
#include "core/play_session.h"
#include "gameplay/rewrite_session_layout.h"
#include "resources/rewrite_resource_layout.h"
#include "gameplay/actors/rewrite_teleport_layout.h"
#include "rewrite_missionlife_frame.h"
#include "native_frame_wait.h"

enum {
    MS_PATH=0x499668, MS_INPUT=0x4996c0, MS_PEER_TICK=0x4996c8,
    MS_AUX=0x4996d4, MS_TAIL=0x4996d8, MS_HEAD=0x4996dc,
    MS_ZOOM=0x4996e0, MS_GUIDE=0x511c08, MS_SCORE=0x511d20,
    MS_SAMPLE_AUX=0x511e54, MS_SLOTS=0x511e60,
    MS_FRAME=0x511f40, MS_CAMERA=0x511f48,
    MS_SPLIT=0x511f54,
    MS_RENDERER=0x511f90,
    MS_ROLE=0x511fa0, MS_MAPPED=0x511fa8
};

void fc_guest_runmission(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_start();
#endif
    const uint32_t frame=g_esp-4;
    MEM32(frame)=g_esi;
    g_esi=MEM32(frame+8);
    ms_put(PC_PLAYER_COUNT,0);
    MS_CALL(frame,0x405e70,FC_ENTRY(fc_guest_openmission),g_esi);
    ms_test_al();
    if (!(uint8_t)g_eax) goto done;

    MS_NOARGS(frame,0x405e7c,FC_ENTRY(fc_guest_missionload));
    ms_test_al();
    if ((uint8_t)g_eax) {
        MS_NOARGS(frame,0x405e85,FC_ENTRY(fc_guest_aggregatedrain));
        MS_NOARGS(frame,0x405e8a,FC_ENTRY(fc_guest_menuclose));
        ms_compare_byte(g_eax,1);
        if ((uint8_t)g_eax!=1) {
            ms_put(PC_PHASE,FC_PHASE_LEAVE);
            MS_CALL(frame,0x405e9e,FC_ENTRY(fc_guest_missionoutcome),g_esi);
            goto done;
        }
        MS_NOARGS(frame,0x405eaa,FC_ENTRY(fc_guest_modefont));
        MS_PENDING(frame,0x405eb0,FC_ENTRY(fc_guest_fontselect),g_eax);
        g_eax=ms_word(MS_RENDERER);
        ms_drop(1);
        player_test(g_eax);
        if ((int32_t)g_eax>0) MS_NOARGS(frame,0x405ec1,FC_ENTRY(fc_guest_restorebanks));
        MS_CALL(frame,0x405ec7,FC_ENTRY(fc_guest_missionloop),g_esi);
    }
    MS_CALL(frame,0x405ed0,FC_ENTRY(fc_guest_missionoutcome),g_esi);
done:
    g_eax=0;
    player_test(0);
    g_esi=MEM32(frame);
    g_esp=frame+8;
}

void fc_guest_openmission(void) {
    const uint32_t frame=g_esp-4;
    MEM32(frame)=g_esi;
    MS_NOARGS(frame,0x405ee1,FC_ENTRY(fc_guest_resetviewstate));
    g_eax=ms_word(PC_SESSION);
    g_esi=MEM32(frame+8);
    ms_put(PC_PHASE,FC_PHASE_OPEN);
    ms_put(g_eax+16,4);
    MS_CALL(frame,0x405f01,FC_ENTRY(fc_guest_readeropen),g_esi);
    player_test(g_eax);
    if ((int32_t)g_eax<0) {
        MS_NOARGS(frame,0x405f0d,FC_ENTRY(fc_guest_inputrelease));
        g_eax=ms_low(g_eax,0);
        ms_test_al();
    } else {
        MS_CALL(frame,0x405f17,FC_ENTRY(fc_guest_readerclose),g_eax);
        MS_CALL(frame,0x405f20,FC_ENTRY(fc_guest_missioninit),g_esi);
        g_eax=ms_low(g_eax,1);
    }
    g_esi=MEM32(frame);
    g_esp=frame+8;
}

void fc_guest_resetviewstate(void) {
    player_test(0);
    g_ecx=65536;
    ms_put(PC_CAPTAIN_ACTOR,0);
    ms_put(PC_MISSION_ACCOUNTED,0);
    ms_half(0x499732,0);
    ms_half(0x499730,0);
    ms_half(pc_player_flash(1),0);
    ms_half(pc_player_flash(0),0);
    g_eax=2;
    for (unsigned i=0;i<2;++i) {
        ms_put(MS_ZOOM+8*i,g_ecx);
        ms_put(MS_ZOOM+8*i+4,g_eax);
    }
    g_esp+=4;
}

/* The small lookup also leaves ten bytes in the original guest frame.
   The final probe position, key and match are live at the arena call. */
static void ms_session_mapping(uint32_t p) {
    static const uint8_t mapping[]={0,26,1,28,2,29,3,30,5,50};
    for (unsigned i=0;i<sizeof mapping;++i) MEM8(p+i)=mapping[i];
    for (g_eax=0;g_eax<sizeof mapping;g_eax+=2) {
        g_ecx=MEM8(p+g_eax);
        if (g_ecx==g_esi) {
            g_edx=MEM8(p+g_eax+1);
            ms_put(MS_MAPPED,g_edx);
            player_test(0);
            return;
        }
    }
    player_sub(g_eax,sizeof mapping);
}
void fc_guest_missioninit(void) {
    const uint32_t frame=g_esp-24;
    g_edx=ms_word(PC_SESSION);
    MEM32(frame+8)=g_ebx;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    g_ebx=0;
    ms_put(0x511fb0,0);
    ms_put(0x499670,0);
    ms_put(MS_AUX,0);
    ms_put(MS_INPUT+4,0);
    ms_put(MS_INPUT,0);
    ms_store_byte(0x4996d0,0);
    ms_put(0x511fb4,0);
    ms_put(0x499674,0);
    ms_put(MS_MAPPED,0);
    g_esi=ms_word(g_edx+40);
    ms_session_mapping(frame+12);
    g_esi=MEM32(frame+28);
    ms_put(MS_GUIDE,0);
    ms_put(MS_PATH,g_esi);
    MS_PENDING(frame,0x406048,FC_ENTRY(fc_guest_resetmissionarena),360,150,280,150,252,400);
    g_eax=0;
    ms_drop(6);
    /* Preserve the flags of the six-argument cleanup through STOSD. */
    g_edi=MS_SLOTS;
    for (g_ecx=32;g_ecx;--g_ecx) {
        ms_put(g_edi,0);
        g_edi+=4;
    }
    ms_put(PC_PLAYER_ACTORS,0);
    ms_put(0x511f68,0);
    ms_put(MS_HEAD,0);
    ms_put(MS_TAIL,0);
    ms_put(PC_PLAYER_ACTORS+4,0);
    MS_NOARGS(frame,0x40607a,FC_ENTRY(fc_guest_installend));
    MS_NOARGS(frame,0x40607f,FC_ENTRY(fc_guest_streamcolours));
    MS_NOARGS(frame,0x406084,FC_ENTRY(fc_guest_begin_player_weapons));
    MS_NOARGS(frame,0x406089,FC_ENTRY(fc_guest_clearpool));

    /* Rebuild the table before sending the preserved seed to the RNG. */
    MS_NOARGS(frame,0x40608e,FC_ENTRY(fc_guest_initcounter));
    g_edi=g_eax;
    g_eax=ms_word(MS_ROLE);
    player_sub(g_eax,g_ebx);
    if ((int32_t)g_eax<0) ms_put(0x4996cc,UINT32_MAX);
    else {
        g_esp=frame-4;
        MEM32(g_esp)=g_edi;
        fc_desktop_reject(0x40609f);
    }
    MS_NOARGS(frame,0x4060b5,FC_ENTRY(fc_guest_normtableinit));
    MS_CALL(frame,0x4060bb,FC_ENTRY(fc_guest_rng_seed_streams),g_edi);

    /* Registry construction, stream attachment and camera state. */
    MS_NOARGS(frame,0x4060c3,FC_ENTRY(fc_guest_metersreset));
    MS_NOARGS(frame,0x4060c8,FC_ENTRY(fc_guest_begin_fire_configs));
    MS_NOARGS(frame,0x4060cd,FC_ENTRY(fc_guest_mission_initialize));
    MS_NOARGS(frame,0x4060d2,FC_ENTRY(fc_guest_clearview));
    MS_NOARGS(frame,0x4060d7,FC_ENTRY(fc_guest_actorpalette));
    MS_NOARGS(frame,0x4060dc,FC_ENTRY(fc_guest_clearanim));
    MS_NOARGS(frame,0x4060e1,FC_ENTRY(fc_guest_begin_scheduled_rules));
    MS_NOARGS(frame,0x4060e6,FC_ENTRY(fc_guest_spawnvectorinit));
    MS_NOARGS(frame,0x4060eb,FC_ENTRY(fc_guest_reset_graph_count));
    MS_NOARGS(frame,0x4060f0,FC_ENTRY(fc_guest_modelworkinit));
    MS_NOARGS(frame,0x4060f5,FC_ENTRY(fc_guest_initterrain));
    MS_CALL(frame,0x4060fb,FC_ENTRY(fc_guest_setmodeltables),g_eax);
    MS_NOARGS(frame,0x406103,FC_ENTRY(fc_guest_viewlistsinit));
    MS_NOARGS(frame,0x406108,FC_ENTRY(fc_guest_radioreset));
    MS_CALL(frame,0x40610e,FC_ENTRY(fc_guest_openstream),g_esi);
    ms_put(PC_MISSION_COUNTDOWN,0);
    MS_NOARGS(frame,0x40611c,FC_ENTRY(fc_guest_installend));
    MS_NOARGS(frame,0x406121,FC_ENTRY(fc_guest_decalpoolinit));
    MS_NOARGS(frame,0x406126,FC_ENTRY(fc_guest_cleargroups));
    MS_NOARGS(frame,0x40612b,FC_ENTRY(fc_guest_proppoolinit));
    MS_NOARGS(frame,0x406130,FC_ENTRY(fc_guest_clearscript));
    MS_NOARGS(frame,0x406135,FC_ENTRY(fc_guest_fragmentpoolinit));
    MS_CALL(frame,0x40613b,FC_ENTRY(fc_guest_initdefinitions),g_esi);
    MS_NOARGS(frame,0x406143,FC_ENTRY(fc_guest_cleareffects));
    MS_NOARGS(frame,0x406148,FC_ENTRY(fc_guest_inputsetup));
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebx=MEM32(frame+8);
    player_add(frame+12,12);
    g_esp=frame+28;
}

void fc_guest_missionload(void) {
    const uint32_t frame=g_esp-8;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    ms_put(PC_MISSION_ACCOUNTED,0);
    ms_put(PC_MISSION_CLOCK,0);
    ms_put(PC_MISSION_DELTA,FC_MISSION_MIN_STEP);
    MS_NOARGS(frame,0x4062f0,FC_ENTRY(fc_guest_pumpmessages));
    ms_compare_byte(g_eax,1);
    if ((uint8_t)g_eax==1) MS_CALL(frame,0x4062fb,FC_ENTRY(fc_guest_requestexit),UINT32_MAX);

    /* The queue can publish phase 4 while loading a single control record. */
    g_eax=ms_word(PC_PHASE);
    g_edi=4;
    uint32_t phase=g_eax;
    for (;;) {
        player_sub(phase,g_edi);
        if (phase==g_edi) break;
        MS_NOARGS(frame,0x406311,FC_ENTRY(fc_guest_loadpercent));
        MSProgress progress=ms_meter(g_eax);
        g_edx=progress.bias;
        g_eax=progress.pixels;
        player_sub(progress.scaled,200);
        MS_CALL(frame,0x40633c,FC_ENTRY(fc_guest_setprogress),g_eax);
        MS_NOARGS(frame,0x406344,FC_ENTRY(fc_guest_drainresources));
        phase=ms_word(PC_PHASE);
    }
    MS_CALL(frame,0x406353,FC_ENTRY(fc_guest_fillback),0);
    MS_CALL(frame,0x40635d,FC_ENTRY(fc_guest_radioupdate),0);
    MS_CALL(frame,0x406367,FC_ENTRY(fc_guest_fillback),0);
    MS_CALL(frame,0x406371,FC_ENTRY(fc_guest_soundenable),1);

    for (g_esi=PC_PLAYER_ACTORS;g_esi<PC_PLAYER_ACTORS+8;g_esi+=g_edi) {
        g_eax=ms_word(g_esi);
        player_test(g_eax);
        if (g_eax) MS_CALL(frame,0x406385,FC_ENTRY(fc_guest_loadammo),g_eax);
    }
    g_eax=ms_word(MS_GUIDE);
    player_test(g_eax);
    if (g_eax) MS_NOARGS(frame,0x4063a0,FC_ENTRY(fc_guest_paircamera));
    g_eax=ms_word(PC_SESSION);
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    ms_put(g_eax+PC_SESSION_STATUS,FC_STATUS_DEFEAT);
    g_eax=ms_low(g_eax,1);
    g_esp=frame+12;
}

/* All tagged records arrive in ECX. A normal registration leaves its
   one argument pending. Cnon leaves the record alone and has no call.
   Cctr changes the phase before the allocator can observe its release. */
static int ms_register(uint32_t frame) {
    const uint32_t key=ms_last_key(g_eax);
    player_sub(g_eax,key);
    switch (g_eax) {
    case MS_CNON: return 0;
    case MS_CCTR:
        g_eax=ms_word(g_ecx+28);
        player_sub(g_eax,g_edi);
        g_eax-=g_edi;
        if (!g_eax) {
            ms_put(PC_PHASE,g_ebp);
            MS_PENDING(frame,0x4064fd,FC_ENTRY(fc_guest_poolfree),g_ecx);
            break;
        }
        player_flags(FK_DEC,g_eax,1,g_flag_cf);
        if (!--g_eax) {
            ms_put(PC_PHASE,g_ebx);
            MS_PENDING(frame,0x4064ec,FC_ENTRY(fc_guest_poolfree),g_ecx);
        } else MS_PENDING(frame,0x4065f5,FC_ENTRY(fc_guest_poolfree),g_ecx);
        break;
    case MS_CACT: MS_PENDING(frame,0x4064ae,FC_ENTRY(fc_guest_setupactor),g_ecx); break;
    case MS_CBMP: MS_PENDING(frame,0x4064cd,FC_ENTRY(fc_guest_registerbitmap),g_ecx); break;
    case MS_CDCS: MS_PENDING(frame,0x40651c,FC_ENTRY(fc_guest_loadsequence),g_ecx); break;
    case MS_CFNT: MS_PENDING(frame,0x406527,FC_ENTRY(fc_guest_fonthandle),g_ecx); break;
    case MS_CFUN: MS_PENDING(frame,0x406546,FC_ENTRY(fc_guest_load_scheduled_rules),g_ecx); break;
    case MS_CNET: MS_PENDING(frame,0x406551,FC_ENTRY(fc_guest_load_route_graph),g_ecx); break;
    case MS_COBJ: MS_PENDING(frame,0x406575,FC_ENTRY(fc_guest_loadmodel),g_ecx); break;
    case MS_CPTC: MS_PENDING(frame,0x406590,FC_ENTRY(fc_guest_cellgridload),g_ecx); break;
    case MS_CPYR: MS_PENDING(frame,0x406598,FC_ENTRY(fc_guest_pyrupload),g_ecx); break;
    case MS_CSAC: MS_PENDING(frame,0x4065b0,FC_ENTRY(fc_guest_loadtemplate),g_ecx); break;
    case MS_CSFX: MS_PENDING(frame,0x4065b8,FC_ENTRY(fc_guest_loadbatch),g_ecx); break;
    case MS_CATL:
    case MS_CTIL: MS_PENDING(frame,0x4065d8,FC_ENTRY(fc_guest_terrainretain),g_ecx); break;
    case MS_RPNS: MS_PENDING(frame,0x4065fd,FC_ENTRY(fc_guest_register_rpns),g_ecx); break;
    case MS_CSHD:
    case MS_CWAV: MS_PENDING(frame,0x406605,FC_ENTRY(fc_guest_audioresource),g_ecx); break;
    case MS_CTOS: MS_PENDING(frame,0x40660d,FC_ENTRY(fc_guest_tosretain),g_ecx); break;
    default:
        if (key==MS_CSHD) MS_PENDING(frame,0x4065d0,FC_ENTRY(fc_guest_poolfree),g_ecx);
        else MS_PENDING(frame,0x4065f5,FC_ENTRY(fc_guest_poolfree),g_ecx);
        break;
    }
    return 1;
}

/* ESI holds the successor across callbacks. Reload the relocation base
   separately for each field. In the FIFO, update the successor's back
   link twice when unlinking the head, just as on the original PC. */
static void ms_drain(uint32_t entry) {
    uint32_t frame=g_esp;
    switch (entry) {
    case 0x4063d4: goto append;
    case 0x4063f7: goto publish;
    case 0x406421: goto visit;
    case 0x40644c: goto unlink_back;
    case 0x40646a: goto relocate;
    case 0x406612: frame+=4; goto release_arg;
    case 0x406615: goto advance;
    case 0x40661f: goto done;
    }
    frame-=16;
    MEM32(frame+12)=g_ebx;
    MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    MS_PENDING(frame,0x4063c6,FC_ENTRY(fc_guest_pollresource),1);
    g_edi=0;
    ms_drop(1);
    while (g_eax!=g_edi) {
append:
        ms_put(g_eax+PC_RESOURCE_NEXT,g_edi);
        ms_put(g_eax+PC_RESOURCE_PREVIOUS,g_edi);
        g_ecx=ms_word(MS_TAIL);
        player_sub(g_ecx,g_edi);
        if (g_ecx==g_edi) ms_put(MS_HEAD,g_eax);
        else {
            ms_put(g_ecx+PC_RESOURCE_NEXT,g_eax);
            g_ecx=ms_word(MS_TAIL);
            ms_put(g_eax+PC_RESOURCE_PREVIOUS,g_ecx);
        }
publish:
        ms_put(MS_TAIL,g_eax);
        MS_CALL(frame,0x4063fd,FC_ENTRY(fc_guest_pollresource),g_edi);
    }
    g_ecx=ms_word(MS_HEAD);
    player_sub(g_ecx,g_edi);
    if (g_ecx==g_edi) goto done;
    g_ebx=4;
    g_ebp=2;
    do {
visit:
        g_edx=ms_word(PC_PHASE);
        g_eax=ms_word(g_ecx+PC_RESOURCE_NEXT);
        g_esi=g_eax;
        if (g_edx==g_ebx) goto advance;
        g_edx=ms_word(g_ecx+PC_RESOURCE_PREVIOUS);
        if (g_edx!=g_edi) ms_put(g_edx+PC_RESOURCE_NEXT,g_eax);
        else {
            ms_put(MS_HEAD,g_eax);
            if (g_eax!=g_edi) ms_put(g_eax+PC_RESOURCE_PREVIOUS,g_edi);
        }
unlink_back:
        g_eax=ms_word(g_ecx+PC_RESOURCE_NEXT);
        if (g_eax!=g_edi) {
            g_edx=ms_word(g_ecx+PC_RESOURCE_PREVIOUS);
            ms_put(g_eax+PC_RESOURCE_PREVIOUS,g_edx);
        } else {
            g_eax=ms_word(g_ecx+PC_RESOURCE_PREVIOUS);
            ms_put(MS_TAIL,g_eax);
            if (g_eax!=g_edi) ms_put(g_eax+PC_RESOURCE_NEXT,g_edi);
        }
relocate:
        g_eax=ms_word(PC_RPNS_BASE);
        g_edx=ms_word(pc_resource_offset_slot(g_ecx,0))+g_eax;
        g_eax=ms_word(pc_resource_offset_slot(g_ecx,1));
        ms_put(pc_resource_offset_slot(g_ecx,0),g_edx);
        g_edx=ms_word(PC_RPNS_BASE);
        g_eax+=g_edx;
        g_edx=ms_word(pc_resource_offset_slot(g_ecx,2));
        ms_put(pc_resource_offset_slot(g_ecx,1),g_eax);
        g_eax=ms_word(PC_RPNS_BASE);
        g_edx+=g_eax;
        g_eax=ms_word(g_ecx+PC_RESOURCE_TAG);
        ms_put(pc_resource_offset_slot(g_ecx,2),g_edx);
        if (ms_register(frame)) {
release_arg:
            ms_drop(1);
        }
advance:
        player_sub(g_esi,g_edi);
        g_ecx=g_esi;
    } while (g_esi!=g_edi);
done:
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_ebx=MEM32(frame+12);
    g_esp=frame+20;
}
void fc_guest_drainresources(void) { ms_drain(0x4063c0); }
void fc_guest_resume_drainresources_0(void) { ms_drain(0x4063d4); }
void fc_guest_resume_drainresources_1(void) { ms_drain(0x4063f7); }
void fc_guest_resume_drainresources_2(void) { ms_drain(0x406421); }
void fc_guest_resume_drainresources_3(void) { ms_drain(0x40644c); }
void fc_guest_resume_drainresources_4(void) { ms_drain(0x40646a); }
void fc_guest_resume_drainresources_5(void) { ms_drain(0x406612); }
void fc_guest_resume_drainresources_6(void) { ms_drain(0x406615); }
void fc_guest_resume_drainresources_7(void) { ms_drain(0x40661f); }

void fc_guest_drainoutro(void) {
    MS_CALL(g_esp,0x406812,FC_ENTRY(fc_guest_presentclear),0);
    ms_drain(0x4063c0);
}

/* A jump into the same three releases is also the tail of missionrelease.
   Fetch each pointer only after the previous release has completed. */
static void ms_release_pools(uint32_t frame) {
    g_eax=ms_word(0x50e8e8);
    MS_PENDING(frame,0x436586,FC_ENTRY(fc_guest_poolfree),g_eax);
    g_ecx=ms_word(0x50e8dc);
    ms_drop(1);
    MS_PENDING(frame,0x436595,FC_ENTRY(fc_guest_poolfree),g_ecx);
    g_edx=ms_word(0x50e8e0);
    ms_drop(1);
    MS_CALL(frame,0x4365a4,FC_ENTRY(fc_guest_poolfree),g_edx);
    g_esp=frame+4;
}
void fc_guest_releasepools(void) { ms_release_pools(g_esp); }

void fc_guest_missionrelease(void) {
    const uint32_t frame=g_esp;
    g_eax=ms_word(MS_AUX);
    player_test(g_eax);
    if (g_eax) MS_CALL(frame,0x40676a,FC_ENTRY(fc_guest_poolfree),g_eax);
    MS_NOARGS(frame,0x406772,FC_ENTRY(fc_guest_draineffects));
    MS_CALL(frame,0x406779,FC_ENTRY(fc_guest_effectrelease),2);
    MS_NOARGS(frame,0x406781,FC_ENTRY(fc_guest_fragmentpoolfree));
    MS_NOARGS(frame,0x406786,FC_ENTRY(fc_guest_closestream));
    MS_NOARGS(frame,0x40678b,FC_ENTRY(fc_guest_mission_stop));
    MS_NOARGS(frame,0x406790,FC_ENTRY(fc_guest_end_scheduled_rules));
    MS_NOARGS(frame,0x406795,FC_ENTRY(fc_guest_installend));
    MS_NOARGS(frame,0x40679a,FC_ENTRY(fc_guest_pyrrelease));
    MS_NOARGS(frame,0x40679f,FC_ENTRY(fc_guest_decalpoolfree));
    MS_NOARGS(frame,0x4067a4,FC_ENTRY(fc_guest_proppoolfree));
    MS_NOARGS(frame,0x4067a9,FC_ENTRY(fc_guest_regionclear));
    MS_NOARGS(frame,0x4067ae,FC_ENTRY(fc_guest_modelworkfree));
    MS_NOARGS(frame,0x4067b3,FC_ENTRY(fc_guest_terrainclear));
    MS_NOARGS(frame,0x4067b8,FC_ENTRY(fc_guest_viewlistsfree));
    MS_NOARGS(frame,0x4067bd,FC_ENTRY(fc_guest_fontrelease));
    MS_NOARGS(frame,0x4067c2,FC_ENTRY(fc_guest_installend));
    MS_NOARGS(frame,0x4067c7,FC_ENTRY(fc_guest_cameraclear));
    MS_NOARGS(frame,0x4067cc,FC_ENTRY(fc_guest_clearactors));
    MS_NOARGS(frame,0x4067d1,FC_ENTRY(fc_guest_end_player_weapons));
    MS_NOARGS(frame,0x4067d6,FC_ENTRY(fc_guest_spawnvectorfree));
    MS_NOARGS(frame,0x4067db,FC_ENTRY(fc_guest_end_fire_configs));
    MS_NOARGS(frame,0x4067e0,FC_ENTRY(fc_guest_installend));
    MS_NOARGS(frame,0x4067e5,FC_ENTRY(fc_guest_descriptorclear));
    MS_NOARGS(frame,0x4067ea,FC_ENTRY(fc_guest_audioreset));
    MS_NOARGS(frame,0x4067ef,FC_ENTRY(fc_guest_normtablefree));
    MS_NOARGS(frame,0x4067f4,FC_ENTRY(fc_guest_installend));
    MS_NOARGS(frame,0x4067f9,FC_ENTRY(fc_guest_installend));
    ms_release_pools(frame);
}

/* The stream can complete before its associated sound. A resumed poll
   inherits the phase to wait for and does not restart the stream. */
static void ms_outro_wait(uint32_t frame) {
    for (;;) {
        uint32_t phase=ms_word(PC_PHASE);
        player_sub(phase,g_edi);
        if (phase!=g_edi) {
            MS_NOARGS(frame,0x40669a,FC_ENTRY(fc_guest_speechactive));
            ms_test_al();
            if (!(uint8_t)g_eax) return;
        }
        g_eax=ms_word(PC_MISSION_CLOCK);
        g_edx=ms_word(PC_MISSION_ACCOUNTED);
        ms_put(PC_MISSION_ACCOUNTED,g_eax);
        player_sub(g_eax,g_edx);
        g_ecx=g_eax-g_edx;
        ms_put(PC_MISSION_DELTA,g_ecx);
        MS_NOARGS(frame,0x4066bd,FC_ENTRY(fc_guest_drainoutro));
    }
}

static void ms_finish(uint32_t frame) {
    MS_CALL(frame,0x406703,FC_ENTRY(fc_guest_soundenable),0);
    MS_NOARGS(frame,0x40670b,FC_ENTRY(fc_guest_interruptspeech));
    MS_NOARGS(frame,0x406710,FC_ENTRY(fc_guest_audioreset));
    g_eax=ms_word(PC_SESSION);
    g_ecx=MEM32(frame+8);
    ms_put(g_eax+0x60,0);
    MS_CALL(frame,0x406726,FC_ENTRY(fc_guest_missionrelease),g_ecx);
    g_edi=MEM32(frame);
    g_esp=frame+8;
}

static void ms_end_outro(uint32_t frame) {
    g_edx=ms_word(PC_SESSION);
    ms_put(g_edx+PC_SESSION_STATUS,FC_STATUS_SUCCESS);
    ms_finish(frame);
}

/* Retry and automatic reload publish the same status through different
   caller registers. The menu still inspects the original phase. */
static void ms_outcome(uint32_t frame,enum FcFinishAction action) {
    switch (action) {
    case FC_FINISH_LEAVE:
        g_eax=ms_word(PC_SESSION);
        ms_put(g_eax+PC_SESSION_STATUS,FC_STATUS_LEAVE);
        break;
    case FC_FINISH_RETRY:
        g_ecx=ms_word(PC_SESSION);
        ms_put(g_ecx+PC_SESSION_STATUS,FC_STATUS_RETRY);
        break;
    case FC_FINISH_RELOAD:
        g_edx=ms_word(PC_SESSION);
        ms_put(g_edx+PC_SESSION_STATUS,FC_STATUS_RETRY);
        break;
    case FC_FINISH_OUTRO:
        g_eax=ms_word(PC_MISSION_COUNTDOWN);
        player_test(g_eax);
        if (!g_eax) {
            g_edi=FC_PHASE_OUTRO;
            ms_put(PC_PHASE,g_edi);
            ms_outro_wait(frame);
        }
        ms_end_outro(frame);
        return;
    case FC_FINISH_COMPARE:
        g_eax=ms_word(PC_SESSION);
        g_ecx=ms_word(g_eax+PC_SESSION_RESULT_A);
        g_edx=ms_word(g_eax+PC_SESSION_RESULT_B);
        player_sub(g_ecx,g_edx);
        ms_put(g_eax+PC_SESSION_STATUS,fc_assault_won(g_ecx,g_edx));
        break;
    case FC_FINISH_OTHER:
        g_edx=ms_word(PC_SESSION);
        ms_put(g_edx+PC_SESSION_STATUS,FC_STATUS_OTHER);
        break;
    }
    ms_finish(frame);
}

void fc_guest_missionoutcome(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_phase();
#endif
    uint32_t frame=g_esp-4;
    uint32_t phase=ms_word(PC_PHASE);
    MEM32(frame)=g_edi;
    /* Preserve the original indexed read in diagnostic builds. */
    g_eax=phase-FC_PHASE_LEAVE;
    unsigned last=FC_PHASE_RELOAD-FC_PHASE_LEAVE;
    player_sub(g_eax,last);
    if (g_eax<=last) ms_selector(0x406730,g_eax);
    ms_outcome(frame,fc_finish_action(phase));
}
void fc_guest_resume_missionoutcome_0(void) { ms_outcome(g_esp,FC_FINISH_RETRY); }
void fc_guest_resume_missionoutcome_1(void) { ms_outcome(g_esp,FC_FINISH_RELOAD); }
void fc_guest_resume_missionoutcome_2(void) { ms_outcome(g_esp,FC_FINISH_LEAVE); }
void fc_guest_resume_missionoutcome_3(void) { ms_outcome(g_esp,FC_FINISH_OUTRO); }
void fc_guest_resume_missionoutcome_4(void) {
    uint32_t frame=g_esp;
    ms_outro_wait(frame);
    ms_end_outro(frame);
}
void fc_guest_resume_missionoutcome_5(void) { ms_outcome(g_esp,FC_FINISH_COMPARE); }
void fc_guest_resume_missionoutcome_6(void) { ms_outcome(g_esp,FC_FINISH_OTHER); }
void fc_guest_resume_missionoutcome_7(void) { ms_finish(g_esp); }

#if defined(FC_DESKTOP_PLAYER) && defined(FC_COMPILED_BOOT)
void fc_wait_live_frame(void);
#endif
/* Keep both clock queries on each wait iteration. The second sample can
   also carry a playback adjustment. Later consumers always reload the
   elapsed time because the preceding controls can revise it. */
void fc_guest_missiontick(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_tick();
#endif
    const uint32_t frame=g_esp-8;
    MEM32(frame+4)=g_ebx;
    MEM32(frame)=g_esi;
    g_esi=ms_word(MS_ROLE);
    for (;;) {
        player_test(g_esi);
        if ((int32_t)g_esi<0) {
            MS_NOARGS(frame,0x406a51,FC_ENTRY(fc_guest_playticks));
            ms_put(PC_MISSION_CLOCK,g_eax);
            MS_NOARGS(frame,0x406a5b,FC_ENTRY(fc_guest_realticks));
            ms_put(MS_SAMPLE_AUX,g_eax);
        } else {
            g_esp=frame;
            fc_desktop_reject(0x406a3c);
        }
        g_esi=ms_word(MS_ROLE);
        g_edx=ms_word(PC_MISSION_CLOCK);
        g_ecx=ms_word(PC_MISSION_ACCOUNTED);
        g_eax=g_edx-g_ecx;
        if ((int32_t)g_esi>=0 || !ms_wait_for_clock(g_edx,g_ecx)) break;
#if defined(FC_DESKTOP_PLAYER) && defined(FC_COMPILED_BOOT)
        /* Never reuse a rejected pair. The next iteration samples both
           clocks again, even when the host missed its requested wake. */
        if (fc_frame_early(g_eax)) fc_wait_live_frame();
#endif
    }
    g_ecx=ms_word(MS_GUIDE);
    ms_put(PC_MISSION_DELTA,g_eax);
    if (g_ecx) {
        g_ebx=ms_low(g_ebx,ms_byte(g_ecx+0x11c));
        if ((uint8_t)g_ebx) {
            g_ecx=ms_low(g_ecx,ms_byte(g_ecx+0x11d));
            if ((uint8_t)g_ecx) {
                g_ecx&=255;
                g_eax=ms_guide_ticks(g_ecx);
                ms_put(PC_MISSION_DELTA,g_eax);
            }
        }
    }
    if (ms_at_limit(g_eax)) {
        g_eax=FC_MISSION_MAX_STEP;
        ms_put(PC_MISSION_DELTA,g_eax);
    }
    player_test(g_esi);
    if ((int32_t)g_esi<0) {
        MS_NOARGS(frame,0x406acc,FC_ENTRY(fc_guest_sampleplayers));
        g_edx=ms_word(PC_MISSION_CLOCK);
        g_eax=ms_word(PC_MISSION_DELTA);
    }
    ms_put(PC_MISSION_ACCOUNTED,g_edx);
    MS_PENDING(frame,0x406ae3,FC_ENTRY(fc_guest_message_service),g_eax);
    g_ecx=ms_word(PC_MISSION_DELTA);
    ms_drop(1);
    MS_PENDING(frame,0x406af2,FC_ENTRY(fc_guest_lightgrid),g_ecx);
    g_edx=ms_word(PC_MISSION_DELTA);
    ms_drop(1);
    MS_CALL(frame,0x406b01,FC_ENTRY(fc_guest_channels),g_edx);
    MS_NOARGS(frame,0x406b09,FC_ENTRY(fc_guest_palettephase));
    g_esi=MEM32(frame);
    g_ebx=MEM32(frame+4);
    g_esp=frame+12;
}

/* Leave four words on the stack. The mixer can be entered directly here
   after either the guide path or the ordinary player-camera handoff. */
static void ms_listener_args(uint32_t frame) {
    uint32_t player=PC_PLAYER_ACTORS+4*g_esi;
    g_eax=ms_word(g_eax+0xac);
    g_ecx=ms_i8(g_eax+0xac);
    MS_PENDING(frame,0x4068f4,FC_ENTRY(fc_guest_viewselect),g_ecx);
    g_ecx=ms_word(MS_GUIDE);
    g_eax=ms_word(MS_CAMERA);
    ms_drop(1);
    g_esp=frame-16;
    MEM32(frame-4)=g_esi;
    if (g_ecx!=g_edi) {
        g_edx=ms_word(g_eax+32);
        g_eax+=0x7c;
        MEM32(frame-8)=g_edx;
        player_add(g_ecx,0x50);
        g_ecx+=0x50;
        MEM32(frame-16)=g_ecx;
    } else {
        g_ecx=ms_word(g_eax+32);
        g_edx=ms_word(player);
        g_eax+=0x7c;
        MEM32(frame-8)=g_ecx;
        player_add(g_edx,0x50);
        g_edx+=0x50;
        MEM32(frame-16)=g_edx;
    }
    MEM32(frame-12)=g_eax;
}

static void ms_loop(uint32_t entry) {
    uint32_t frame=g_esp;
    uint32_t count,phase;
    switch (entry) {
    case 0x40687d: goto refresh;
    case 0x406882: goto run;
    case 0x4068c6: goto rendered;
    case 0x4068d7: goto listener;
    case 0x40692d: frame+=16; goto mix;
    case 0x40694f: goto digit;
    case 0x406963: goto submit;
    case 0x40699e: goto clear;
    case 0x4069a5: goto advance;
    case 0x4069af: goto sounds;
    case 0x406a01: goto done;
    }
    frame-=16;
    MEM32(frame+12)=g_ebx;
    MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    g_edi=0;
    player_test(0);
    ms_put(PC_MISSION_DELTA,FC_MISSION_MIN_STEP);
    ms_put(MS_FRAME,0);
    MS_PENDING(frame,0x406837,FC_ENTRY(fc_guest_seekcounter),g_edi);
    g_eax=ms_word(PC_MISSION_DELTA);
    ms_drop(1);
    ms_put(PC_MISSION_ACCOUNTED,0u-g_eax);
    g_eax=ms_word(MS_ROLE);
    ms_put(MS_SAMPLE_AUX,g_edi);
    ms_put(PC_MISSION_CLOCK,g_edi);
    if ((int32_t)g_eax<0) {
        g_eax=ms_word(PC_PLAYER_COUNT);
        g_ecx=g_eax==2;
        ms_store_byte(MS_SPLIT,g_ecx);
    }
    g_ebp=FC_PHASE_BOARD;
    g_ebx=1;
refresh:
    g_eax=ms_word(PC_PHASE);
run:
    player_sub(g_eax,FC_PHASE_PLAY);
    if (g_eax!=FC_PHASE_PLAY) {
        player_sub(g_eax,g_ebp);
        if (g_eax!=g_ebp) {
            player_sub(g_eax,FC_PHASE_PAUSE);
            if (g_eax!=FC_PHASE_PAUSE) goto done;
        }
    }
    ms_inc(MS_FRAME);
    MS_NOARGS(frame,0x40689a,FC_ENTRY(fc_guest_pumpmessages));
    ms_compare_byte(g_eax,g_ebx);
    if ((uint8_t)g_eax==(uint8_t)g_ebx) MS_CALL(frame,0x4068a5,FC_ENTRY(fc_guest_requestexit),UINT32_MAX);
    MS_NOARGS(frame,0x4068ad,FC_ENTRY(fc_guest_missiontick));
    count=ms_word(PC_PLAYER_COUNT);
    player_sub(count,g_ebx);
    if (count==g_ebx) MS_NOARGS(frame,0x4068ba,FC_ENTRY(fc_guest_singleview));
    else MS_NOARGS(frame,0x4068c1,FC_ENTRY(fc_guest_splitview));
rendered:
    g_edx=ms_word(PC_MISSION_DELTA);
    MS_CALL(frame,0x4068cd,FC_ENTRY(fc_guest_propvoice),g_edx);
    g_esi=0;
    do {
listener:
        g_eax=ms_word(PC_PLAYER_ACTORS+4*g_esi);
        player_sub(g_eax,g_edi);
        if (g_eax==g_edi) goto sounds;
        ms_listener_args(frame);
mix:
        ms_invoke(0x40692d,FC_ENTRY(fc_guest_listener));
        g_eax=ms_word(MS_ROLE);
        ms_drop(4);
        if ((int32_t)g_eax>=(int32_t)g_edi) goto advance;
        player_sub(g_eax,g_edi);
        MS_NOARGS(frame,0x40693e,FC_ENTRY(fc_guest_inputshortcuts));
        player_sub(g_eax,6);
        if (g_eax>6) goto advance;
        ms_selector(0x406a08,g_eax);
        switch (g_eax) {
        case 0: break;
        case 1: case 2: case 3: case 4:
digit:
            g_ecx=ms_word(MS_INPUT+4*g_esi);
            g_edx=ms_cheat_digit(g_ecx,g_eax);
            ms_put(MS_INPUT+4*g_esi,g_edx);
            break;
        case 5:
submit:
            g_eax=ms_word(MS_INPUT+4*g_esi);
            MS_CALL(frame,0x40696c,FC_ENTRY(fc_guest_applycode),g_eax,g_esi);
            ms_test_al();
            if ((uint8_t)g_eax) goto clear;
            g_ecx=ms_word(PC_PLAYER_ACTORS+4*g_esi);
            MS_PENDING(frame,0x406982,FC_ENTRY(fc_guest_soundevent),9,g_ecx);
            g_edx=ms_word(PC_PLAYER_ACTORS+4*g_esi);
            ms_drop(2);
            MS_CALL(frame,0x406994,FC_ENTRY(fc_guest_soundevent),21,g_edx);
            break;
        case 6:
clear:
            ms_put(MS_INPUT+4*g_esi,g_edi);
            break;
        }
advance:
        ++g_esi;
        player_sub(g_esi,2);
    } while ((int32_t)g_esi<2);
sounds:
    MS_CALL(frame,0x4069b0,FC_ENTRY(fc_guest_listener_count),g_esi);
    MS_NOARGS(frame,0x4069b8,FC_ENTRY(fc_guest_soundtick));
    phase=ms_word(PC_PHASE);
    player_sub(phase,g_ebp);
    if (phase==g_ebp) {
        g_eax=ms_word(MS_ROLE);
        player_flags(FK_TEST,g_eax,15,0);
        g_eax&=15;
        ms_put(MS_SCORE,g_eax);
        MS_NOARGS(frame,0x4069d2,FC_ENTRY(fc_guest_resultsboard));
        MS_CALL(frame,0x4069d8,FC_ENTRY(fc_guest_submitpackets),g_ebx);
    }
    MS_NOARGS(frame,0x4069e0,FC_ENTRY(fc_guest_pausemenu));
    g_eax=ms_word(PC_PHASE);
    player_sub(g_eax,FC_PHASE_PLAY);
    if (g_eax!=FC_PHASE_PLAY) {
        player_sub(g_eax,g_ebp);
        if (g_eax!=g_ebp) goto run;
    }
    MS_NOARGS(frame,0x4069f7,FC_ENTRY(fc_guest_framefinish));
    goto refresh;
done:
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_ebx=MEM32(frame+12);
    g_esp=frame+20;
}
void fc_guest_missionloop(void) { ms_loop(0x406820); }
void fc_guest_resume_missionloop_0(void) { ms_loop(0x40687d); }
void fc_guest_resume_missionloop_1(void) { ms_loop(0x406882); }
void fc_guest_resume_missionloop_2(void) { ms_loop(0x4068c6); }
void fc_guest_resume_missionloop_3(void) { ms_loop(0x4068d7); }
void fc_guest_resume_missionloop_4(void) { ms_loop(0x40692d); }
void fc_guest_resume_missionloop_5(void) { ms_loop(0x40694f); }
void fc_guest_resume_missionloop_6(void) { ms_loop(0x406963); }
void fc_guest_resume_missionloop_7(void) { ms_loop(0x40699e); }
void fc_guest_resume_missionloop_8(void) { ms_loop(0x4069a5); }
void fc_guest_resume_missionloop_9(void) { ms_loop(0x4069af); }
void fc_guest_resume_missionloop_10(void) { ms_loop(0x406a01); }
