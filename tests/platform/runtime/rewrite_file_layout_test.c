/* Independent record widths for the PC boundary. The runtime keeps
   guest pointers as words and does not overlay these structs on memory. */
#include <stddef.h>
#include "platform/runtime/rewrite_file_layout.h"
#include "resources/rewrite_reader_layout.h"

typedef struct {
    uint32_t cursor,left,buffer,flags,descriptor;
    uint8_t scratch[4];
    uint32_t capacity,aux;
} Stream;
typedef struct {
    uint32_t handle;
    uint8_t flags,lookahead,padding[2];
    uint32_t generation;
    uint8_t lock[24];
} Descriptor;
typedef struct {
    uint32_t next,position,reserved,references;
    uint8_t payload[];
} ReadNode;

#define OFFSET(record,field,name) _Static_assert(offsetof(record,field)==name,#record "." #field)
OFFSET(Stream,cursor,PC_STREAM_CURSOR);
OFFSET(Stream,left,PC_STREAM_LEFT);
OFFSET(Stream,buffer,PC_STREAM_BUFFER);
OFFSET(Stream,flags,PC_STREAM_FLAGS);
OFFSET(Stream,descriptor,PC_STREAM_FD);
OFFSET(Stream,scratch,PC_STREAM_SCRATCH);
OFFSET(Stream,capacity,PC_STREAM_CAPACITY);
OFFSET(Stream,aux,PC_STREAM_AUX);
OFFSET(Descriptor,handle,PC_FD_HANDLE);
OFFSET(Descriptor,flags,PC_FD_FLAGS);
OFFSET(Descriptor,lookahead,PC_FD_LOOKAHEAD);
OFFSET(Descriptor,generation,PC_FD_LOCK_GENERATION);
OFFSET(Descriptor,lock,PC_FD_LOCK);
OFFSET(ReadNode,next,PC_READ_NEXT);
OFFSET(ReadNode,position,PC_READ_POSITION);
OFFSET(ReadNode,references,PC_READ_REFERENCES);
OFFSET(ReadNode,payload,PC_READ_PAYLOAD);

_Static_assert(sizeof(Stream)==FC_STREAM_BYTES && sizeof(Stream)==32,"static stream");
_Static_assert(PC_STREAM_LOCK==sizeof(Stream) && PC_STREAM_HEAP_BYTES==56,"heap stream");
_Static_assert(PC_STREAM_OUT==0x495428 && PC_STREAM_ERR==0x495448,"console streams");
_Static_assert(sizeof(Descriptor)==FC_FD_BYTES && sizeof(Descriptor)==36,"descriptor");
_Static_assert(PC_FD_PAGES+4*(FC_FD_MAX/FC_FD_SLOTS)==PC_FD_LIMIT,"descriptor pages");
_Static_assert(PC_FD_LIMIT+4==PC_STREAM_TABLE,"stream table");

int main(void) { return 0; }
