#ifndef FC_REWRITE_STRATEGY_H
#define FC_REWRITE_STRATEGY_H

void fc_guest_strategy(void);
void fc_guest_weapon_target(void);
void fc_guest_move_target(void);
void fc_guest_set_sky_captain_goal(void);

/* Interior dispatch targets take a live guest frame, never fresh arguments. */
void fc_guest_resume_sky_visit(void);
void fc_guest_resume_sky_inspect(void);
void fc_guest_resume_sky_home_air(void);
void fc_guest_resume_sky_home_ground(void);
void fc_guest_resume_sky_home_heavy(void);
void fc_guest_resume_sky_count_home(void);
void fc_guest_resume_sky_opponent(void);
void fc_guest_resume_sky_player(void);
void fc_guest_resume_sky_air(void);
void fc_guest_resume_sky_ground(void);
void fc_guest_resume_sky_heavy(void);
void fc_guest_resume_sky_outpost(void);
void fc_guest_resume_sky_advance(void);
void fc_guest_resume_sky_protect(void);
void fc_guest_resume_sky_escort_refresh(void);
void fc_guest_resume_sky_patrol_refresh(void);
void fc_guest_resume_sky_range_root(void);
void fc_guest_resume_sky_range_test(void);
void fc_guest_resume_sky_assign(void);
void fc_guest_resume_sky_course_refresh(void);
void fc_guest_resume_sky_course(void);
void fc_guest_resume_sky_fallback(void);
void fc_guest_resume_sky_neutral(void);
void fc_guest_resume_sky_approach(void);
void fc_guest_resume_sky_idle(void);
void fc_guest_resume_sky_override_refresh(void);
void fc_guest_resume_sky_override(void);
void fc_guest_resume_sky_mode(void);
void fc_guest_resume_sky_orders(void);
void fc_guest_resume_sky_claims(void);
void fc_guest_resume_sky_pick_post(void);
void fc_guest_resume_sky_try_post(void);
void fc_guest_resume_sky_next_post(void);

#endif
