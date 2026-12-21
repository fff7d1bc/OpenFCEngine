#ifndef FC_CUSTOM_VALIDATE_H
#define FC_CUSTOM_VALIDATE_H

#include <stdint.h>
#include <stdio.h>

/* Screen a seekable binary file for supported compiled PA maps. The caller
   owns the stream and passes it at offset zero. NULL means the structural
   checks passed and the stream is back at offset zero for hashing. */
const char *fc_custom_problem(FILE *f);

/* Walk Cact and Csac in main-stream file order, including repeated IDs.
   The leading tACT must match the nonzero SHDR record ID. is_template
   marks Csac. Some Cact classes load data only. No script is evaluated.
   Start at offset zero. NULL means success and rewinds the file. On error
   discard any rows already seen. A nonzero visitor result stops the scan. */
typedef int (*FcActorVisitor)(void *ctx,int is_template,uint32_t record,uint8_t actor_class);
const char *fc_visit_mission_actors(FILE *file,FcActorVisitor visit,void *ctx);

#endif
