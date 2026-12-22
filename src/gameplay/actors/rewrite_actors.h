#ifndef FC_REWRITE_ACTORS_H
#define FC_REWRITE_ACTORS_H
#include "gameplay/ai/rewrite_travel.h"
#include "gameplay/weapons/rewrite_field.h"
#include "rewrite_props.h"
#include "rewrite_hinge.h"
#include "gameplay/ai/rewrite_flight.h"

#if defined(FC_TEST_FRAME_TRACE) && FC_TEST_FRAME_TRACE
uint32_t fc_actors_trace_operand(uint32_t address,uint32_t value,unsigned width,unsigned store);
#endif
#if defined(FC_TEST_FRAME_TRACE) && FC_TEST_FRAME_TRACE
void fc_actors_trace_child(uint32_t site,unsigned after);
#endif
#endif
