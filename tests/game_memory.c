/* The module-test player publishes into the caller's directory. Most
   callers start empty and exercise the real Rust region allocator. */
#include "platform/game_memory.h"

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
