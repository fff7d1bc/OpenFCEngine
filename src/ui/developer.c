/* Optional controls for testing. The recorder keeps successful commands
 * in input order. Validate the active player and session before touching
 * inventory, points or protection. */
#include "gameplay/rewrite_session_layout.h"
#include <stdio.h>
#include <string.h>
#include "win32hle.h"
#include "developer.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"

/* Use the ordinary pickup and health handlers through the PC call bridge.
   These entry addresses are separate from recorded developer action IDs. */
enum {
    PC_FIRE_LOOKUP=0x458e90, PC_SUPPLY_COUNT=0x459df0, PC_SUPPLY_REFILL=0x459ed0,
    PC_METER_UPDATE=0x448290, PC_HEALTH_REFRESH=0x42bab0
};

static unsigned enabled, tank_team;
#define BIT(a) (1u << (a))
#define POINT_LIMIT 9999
static int ptr(uint32_t p) { return p>=0x10000000u && p<0x80000000u && !(p&3); }
static int live_actor(uint32_t p) {
    return ptr(p) && (int32_t)MEM32(p+PC_ACTOR_ID)>0 && (int16_t)MEM16(p+PC_ACTOR_HEALTH)>=0;
}
static uint32_t player(int paused) {
    uint32_t p=MEM32(PC_PLAYER_ACTORS), world=MEM32(PC_SESSION);
    uint32_t phase=MEM32(PC_PHASE);
    if((phase!=FC_PHASE_PLAY && !(paused && phase==FC_PHASE_PAUSE)) || MEM8(PC_SAVE_MODE)>FC_MENU_CAMPAIGN || !ptr(world) || !live_actor(p) ||
       MEM8(p+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER || (int16_t)MEM16(p+PC_ACTOR_MAX_HEALTH)<=0) return 0;
    uint32_t v=MEM32(p+PC_ACTOR_PLAYER),proxy=MEM32(p+PC_ACTOR_PROXY);
    if(!ptr(v) || MEM8(v+PC_PLAYER_INDEX)!=0 || (int16_t)MEM16(v+PC_PLAYER_RESPAWN)>0 ||
       !live_actor(proxy) || MEM8(proxy+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER_PROXY || MEM32(proxy+PC_PROXY_OWNER)!=p) return 0;
    return p;
}
static int pa(uint32_t p) {
    return p && !MEM8(PC_SAVE_MODE) && MEM8(PC_SAVE_PA)<FC_ASSAULT_SLOTS &&
        MEM32(MEM32(PC_SESSION)+PC_SESSION_MODE)==FC_SESSION_ASSAULT &&
        (MEM8(p+PC_ACTOR_TEAM)==1 || MEM8(p+PC_ACTOR_TEAM)==2);
}
int fc_dev_boost_counts(unsigned counts[FC_WEAPON_SLOTS]) {
    uint32_t p=player(1);
    if(!p) return 0;
    uint32_t v=MEM32(p+PC_ACTOR_PLAYER);
    for(unsigned i=0;i<FC_WEAPON_SLOTS;i++) {
        int16_t rounds=(int16_t)MEM16(pc_ammo(v,i,FC_AMMO_BOOST));
        counts[i]=rounds>0 ? (unsigned)rounds : 0;
    }
    return 1;
}
static int refill(uint32_t p,enum FcAmmoBank bank) {
    /* Preflight all definitions before any refill: the player expects a valid
     * definition. Use the same option-dependent cap as a pickup. */
    uint32_t v=MEM32(p+PC_ACTOR_PLAYER);
    for(unsigned i=0;i<FC_WEAPON_SLOTS;i++) {
        uint32_t id=MEM8(pc_weapon_id(v,i));
        uint32_t definition=hle_call_guest(PC_FIRE_LOOKUP,1,&id);
        if(!definition) return 0;
        /* Activating a zero-capacity variant would swap the descriptors
         * without a last shot to restore them. Protect custom loadouts. */
        if(bank==FC_AMMO_BOOST) {
            int16_t base=(int16_t)MEM16(pc_variant(definition,bank)+PC_VARIANT_CAPACITY);
            unsigned option=MEM32(pc_weapon_option(MEM32(PC_SESSION),0));
            if(base<=0 || fc_supply_scale(base,option).scaled>INT16_MAX) return 0;
        }
    }
    for(unsigned i=0;i<FC_WEAPON_SLOTS;i++) {
        if(bank==FC_AMMO_BOOST) {
            /* Same routine as a pickup. It initializes the burst and swaps
             * descriptors only on the first grant, then fills to capacity. */
            uint32_t args[]={p,i};
            hle_call_guest(PC_SUPPLY_COUNT,2,args);
        }else{
            uint32_t args[]={p,i,UINT32_MAX,0};
            hle_call_guest(PC_SUPPLY_REFILL,4,args);
        }
    }
    return 1;
}
int fc_dev_on(unsigned action) {
    return action<=FC_DEV_CLEAR && (enabled&BIT(action))!=0;
}
void fc_dev_reset(void) {
    if(enabled) fprintf(stderr,"developer reset flags=%u\n",enabled);
    enabled=0; tank_team=0;
}
int fc_dev_apply(unsigned action) {
    if(action==FC_DEV_CLEAR) { fc_dev_reset(); return 1; }
    if(action<FC_DEV_PROTECT || action>FC_DEV_LAST) return 0;
    uint32_t p=player(1);
    if(!p) return 0;
    switch(action) {
    case FC_DEV_PROTECT: enabled^=BIT(action); break;
    case FC_DEV_UNLIMITED:
        if(!(enabled&BIT(action)) && !refill(p,FC_AMMO_PRIMARY)) return 0;
        enabled^=BIT(action); break;
    case FC_DEV_AMMO: if(!refill(p,FC_AMMO_PRIMARY)) return 0; break;
    case FC_DEV_BOOST: {
        if(!refill(p,FC_AMMO_BOOST)) return 0;
        unsigned counts[FC_WEAPON_SLOTS];
        if(fc_dev_boost_counts(counts))
            fprintf(stderr,"developer boost gun=%u heavy=%u special=%u\n",
                    counts[FC_WEAPON_GUN],counts[FC_WEAPON_HEAVY],counts[FC_WEAPON_SPECIAL]);
        break;
    }
    case FC_DEV_HEAL: {
        uint32_t old=(uint32_t)(int32_t)(int16_t)MEM16(p+PC_ACTOR_HEALTH);
        uint32_t hp=MEM16(p+PC_ACTOR_MAX_HEALTH),v=MEM32(p+PC_ACTOR_PLAYER),proxy=MEM32(p+PC_ACTOR_PROXY);
        MEM16(p+PC_ACTOR_HEALTH)=(uint16_t)hp;
        MEM16(proxy+PC_ACTOR_HEALTH)=(uint16_t)hp;
        uint32_t display[]={v,0,hp};
        hle_call_guest(PC_METER_UPDATE,3,display);
        if(MEM8(p+PC_ACTOR_BANDS) && !(MEM32(p+PC_ACTOR_FLAGS)&FC_ACTOR_SKIP_BANDS)) {
            uint32_t band[]={p,old}; hle_call_guest(PC_HEALTH_REFRESH,2,band);
        }
        break;
    }
    case FC_DEV_POINTS: case FC_DEV_ENEMY_POINTS: {
        if(!pa(p)) return 0;
        unsigned slot=action==FC_DEV_POINTS?0:1;
        uint32_t at=MEM32(PC_SESSION)+PC_SESSION_POINTS+4*slot;
        int32_t before=(int32_t)MEM32(at);
        if(before<0 || before>=POINT_LIMIT) return 0;
        MEM32(at)=(uint32_t)(before>POINT_LIMIT-100?POINT_LIMIT:before+100);
        fprintf(stderr,"developer points side=%u before=%d after=%u\n",slot,before,MEM32(at));
        break;
    }
    case FC_DEV_FRIENDLY: case FC_DEV_ENEMY:
        if(!pa(p)) return 0;
        tank_team=MEM8(p+PC_ACTOR_TEAM);
        enabled^=BIT(action); break;
    default: return 0;
    }
    fprintf(stderr,"developer action=%u flags=%u\n",action,enabled);
    return 1;
}
void fc_dev_update(void) {
    if(enabled&BIT(FC_DEV_UNLIMITED)) {
        uint32_t p=player(0);
        if(p && !refill(p,FC_AMMO_PRIMARY)) {
            enabled&=~BIT(FC_DEV_UNLIMITED);
            fprintf(stderr,"developer unlimited refused missing weapon definition\n");
        }
    }
}
int fc_dev_block_player(uint32_t actor) {
    if(!(enabled&BIT(FC_DEV_PROTECT))) return 0;
    int block=actor && actor==player(0);
    if(block) fprintf(stderr,"developer damage player=%x\n",actor);
    return block;
}
int fc_dev_block_tank(uint32_t actor) {
    if(!(enabled&(BIT(FC_DEV_FRIENDLY)|BIT(FC_DEV_ENEMY)))) return 0;
    uint32_t world=MEM32(PC_SESSION);
    /* Team survives slot-zero death/recovery; no actor pointer is retained.
     * The host resets this binding before each new mission visit. */
    if(MEM32(PC_PHASE)!=FC_PHASE_PLAY || MEM8(PC_SAVE_MODE) || MEM8(PC_SAVE_PA)>=FC_ASSAULT_SLOTS ||
       !ptr(world) || MEM32(world+PC_SESSION_MODE)!=FC_SESSION_ASSAULT || (tank_team!=1 && tank_team!=2) ||
       !live_actor(actor) || MEM8(actor+PC_ACTOR_CLASS)!=FC_CLASS_ANIMATED) return 0;
    unsigned team=MEM8(actor+PC_ACTOR_TEAM), id=MEM16(actor+PC_ACTOR_NUMBER)&32767;
    static const unsigned red[]={75,173,87,205,144},blue[]={77,204,154,172,185};
    if(team!=1 && team!=2) return 0;
    const unsigned *ids=team==1?red:blue;
    unsigned i; for(i=0;i<5 && ids[i]!=id;i++) {}
    if(i==5) return 0;
    unsigned action=team==tank_team?FC_DEV_FRIENDLY:FC_DEV_ENEMY;
    if(!(enabled&BIT(action))) return 0;
    fprintf(stderr,"developer damage tank=%x team=%u template=%u\n",actor,team,id);
    return 1;
}
void fc_dev_unlock(uint8_t p[FC_SAVE_BYTES]) {
    fc_unlock_progress(p);
}
