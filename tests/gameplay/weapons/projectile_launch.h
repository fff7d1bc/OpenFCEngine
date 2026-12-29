#ifndef FC_PROJECTILE_LAUNCH_H
#define FC_PROJECTILE_LAUNCH_H
#include <stddef.h>
#include "gameplay/actors/actor_factory.h"

_Static_assert(sizeof(FcActorSeed)==32 && offsetof(FcActorSeed,number)==16 &&
               offsetof(FcActorSeed,kind)==22 && offsetof(FcActorSeed,channel)==28,"actor seed");
_Static_assert(sizeof(FcActorRequest)==56 && _Alignof(FcActorRequest)==8 &&
               offsetof(FcActorRequest,seed)==4 && offsetof(FcActorRequest,part)==40,
               "local projectile request");
_Static_assert(FC_ACTOR_SHOT==25 && FC_ACTOR_SPLIT==27 && FC_ACTOR_MINE==28,"projectile handlers");
_Static_assert(FC_CLASS_SHOT==2 && FC_CLASS_SPLIT==7 && FC_CLASS_MINE==15,"projectile classes");
#endif
