/* The four command pairs remain visible to class-specific consumers. */
#ifndef FC_NATIVE_MESSAGES_H
#define FC_NATIVE_MESSAGES_H
#include <stdint.h>

enum { FC_INBOX_SIZE=4 };
typedef enum { FC_SELECT_NUMBER, FC_SELECT_GROUP, FC_SELECT_TEAM } FcMessageSelector;
#endif
