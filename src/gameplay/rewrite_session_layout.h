/* Shared session records for the menu, mission and scoreboard.
   Do not cache the session pointer across callbacks. */
#ifndef FC_REWRITE_SESSION_LAYOUT_H
#define FC_REWRITE_SESSION_LAYOUT_H
#include "gameplay/missions/progress_layout.h"

/* Times use 300 units per second. A frame consumes a bounded delta even
   when the sampled clock has advanced further. Mission scripts can read
   the clock and write the end countdown through bound references. */
enum {
    PC_MISSION_ACCOUNTED=0x511e4c, PC_MISSION_CLOCK=0x511ee4,
    PC_MISSION_REAL_CLOCK=0x511e54, /* unpaused sample also recorded for spatial audio */
    PC_FRAME_SERIAL=0x511f40,
    PC_MISSION_DELTA=0x511f58, PC_MISSION_COUNTDOWN=0x511fc0
};

/* Opening the tactical map can stop the world clock. The pause flag
   also covers the pause menu and gates streamed audio. A notice counts
   down per camera submission, including the two halves of split play. */
enum {
    PC_MISSION_NOTICE=0x4996cc, PC_MISSION_FROZEN=0x4996d0, /* u8 */
    PC_MISSION_PAUSED=0x511f68
};

/* The scoreboard allocates its cache on first draw, and the mission
   releases it at teardown. Exit fades run on separate halfword clocks. */
enum { PC_RESULTS_CACHE=0x4996d4, PC_EXIT_AGE=0x499730 };
static inline uint32_t pc_player_exit_age(uint32_t slot) {
    return PC_EXIT_AGE+2u*slot;
}

/* Signed script bytes are stored inline and reset at mission start. */
enum { PC_SCRIPT_BYTES=0x511e60, PC_SCRIPT_BYTE_COUNT=128 };

/* Bank pointers. Scripts access globals and references through PC_SESSION.
   The sample bank supplies the 32 random values prepared at mission start. */
enum {
    PC_SCRIPT_USERS=0x511e48, PC_SCRIPT_SAMPLES=0x511f84, PC_SCRIPT_TIMERS=0x511f88
};
enum { PC_PENDING_SOUND=0x511f8c }; /* UI sound queued until the next HUD update. */

enum {
    PC_PROGRESS=0x511e00,                  /* FC_SAVE_BYTES bytes */
    PC_PAGE_LAYOUT=PC_PROGRESS+FC_SAVE_BYTES,
    PC_PLAYER_SEPARATION=0x50e368, /* Horizontal span of the two pilots in cooperative play. */
    PC_PLAYER_COUNT=0x511f50, PC_SESSION=0x511f80, PC_PHASE=0x511fb8,
    PC_PLAYER_ACTORS=0x511fd0, PC_CAPTAIN_ACTOR=0x511fd8
};

enum {
    PC_SAVE_PA=PC_PROGRESS+FC_SAVE_PA,
    PC_SAVE_CW=PC_PROGRESS+FC_SAVE_CW,
    PC_SAVE_UNLOCKED=PC_PROGRESS+FC_SAVE_UNLOCKED,
    PC_SAVE_MODE=PC_PROGRESS+FC_SAVE_MODE,
    PC_SAVE_REWARDS=PC_PROGRESS+FC_SAVE_REWARDS,
    PC_SAVE_RANK=PC_PROGRESS+FC_SAVE_RANK,
    PC_SAVE_SELECTED=PC_PROGRESS+FC_SAVE_SELECTED,
    PC_SAVE_PLAYERS=PC_PROGRESS+FC_SAVE_PLAYERS,
    PC_SAVE_OPTION=PC_PROGRESS+FC_SAVE_OPTION,
    PC_SAVE_GUN=PC_PROGRESS+FC_SAVE_GUN,
    PC_SAVE_HEAVY=PC_PROGRESS+FC_SAVE_HEAVY,
    PC_SAVE_SPECIAL=PC_PROGRESS+FC_SAVE_SPECIAL,
    PC_SAVE_COMPLETE=PC_PROGRESS+FC_SAVE_COMPLETE,
    PC_SAVE_EFFECTS=PC_PROGRESS+FC_SAVE_EFFECTS,
    PC_SAVE_MUSIC=PC_PROGRESS+FC_SAVE_MUSIC
};

/* 32-bit words relative to the live mission. Each player's difficulty
   affects health and ammunition. Result words are compared for equality,
   without assuming they are scores or player indices. */
enum {
    PC_SESSION_OPTION_ONE=8, PC_SESSION_PLAYERS=12, PC_SESSION_STATUS=16,
    PC_SESSION_LOADOUT=40, PC_SESSION_RESULT_A=64, PC_SESSION_RESULT_B=68, PC_SESSION_LEVEL=76,
    PC_SESSION_MODE=92, PC_SESSION_POINTS=100, PC_SESSION_REWARDS=140, PC_SESSION_OPTION_TWO=152,
    PC_SESSION_REFERENCES=0xe4  /* Four addresses exposed to the mission script. */
};

/* Precinct Assault. Unit totals and unfilled orders are distinct.
   The four ownership words precede the home and special queues, then
   four pairs of outpost orders. Setup clears this range up to EVENT. */
enum {
    PC_SESSION_CPU_POINTS=PC_SESSION_POINTS+4,
    PC_SESSION_GROUND=108, PC_SESSION_AIR=112,
    PC_SESSION_CPU_GROUND=116, PC_SESSION_CPU_AIR=120,
    PC_SESSION_CPU_MODE=156, PC_SESSION_OUTPOSTS=160,
    PC_SESSION_HOME_QUEUE=176, PC_SESSION_SPECIAL_QUEUE=184,
    PC_SESSION_POST_ORDERS=192, PC_SESSION_EVENT=224
};

/* The live session uses words grouped by player, the saved profile uses
   bytes grouped by weapon. */
static inline uint32_t pc_session_weapon_offset(unsigned player,unsigned group) {
    return PC_SESSION_LOADOUT+12*player+4*group;
}
static inline uint32_t pc_saved_weapon(unsigned player,unsigned group) {
    return PC_SAVE_GUN+player+2*group;
}
#endif
