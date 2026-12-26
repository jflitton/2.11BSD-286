/*
 * relay.c as its second run: the same program, with 24000 bytes of
 * memory from the start, so that a process that executes it from
 * /bin/relay needs a larger data segment than it had.
 */
#define	ROOM	24000
#include "relay.c"
