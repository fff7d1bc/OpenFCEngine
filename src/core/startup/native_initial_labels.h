#ifndef FC_NATIVE_INITIAL_LABELS_H
#define FC_NATIVE_INITIAL_LABELS_H

/* Shared label storage. Display captions grow backwards from the
   start of the Unknown label. */
enum { FC_CI_KEYBOARD_NAME=0x486574, FC_CI_UNKNOWN_NAME=0x48676c };

/* Fixed startup messages and peer-menu caption. */
#define FC_MENU_CONNECTION "Linked player"
#define FC_GEOMETRY_TITLE "Future Cop LAPD"
#define FC_GEOMETRY_CONSOLE "\nNot enough memory to start."

#endif
