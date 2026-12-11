/*
 * The console's ioctls for a mouse (cons(4)).  moused(8) uses them to
 * show the mouse's pointer and a selection on the screen being shown,
 * to read that screen's text, and to type a paste on it.  Each acts on
 * the screen shown, whichever screen's device it is made on, and only
 * the super-user may make them.  A cell is numbered row * 80 + column,
 * from 0 at the top left.
 */
#ifndef _MACHINE_CONSOLE_H_
#define	_MACHINE_CONSOLE_H_

struct consmouse {
	short	cm_set;		/* what to change: CM_POINTER, CM_SELECT */
	short	cm_pointer;	/* the pointer's cell; -1 hides it */
	short	cm_from;	/* the selection's first cell */
	short	cm_to;		/* and its last; less than cm_from: none */
	short	cm_flags;	/* returned: CM_REPORT, CM_DRAG, CM_SHIFT */
};

/* cm_set */
#define	CM_POINTER	1
#define	CM_SELECT	2

/* cm_flags */
#define	CM_REPORT	1	/* the program on the screen wants the
				   buttons reported (xterm's mode 1000) */
#define	CM_DRAG		2	/* and moves with a button held (1002) */
#define	CM_SHIFT	4	/* Shift is held */

/* One row's characters. */
struct consrow {
	short	cr_row;		/* 0 to 24 */
	char	cr_text[80];	/* returned */
};

/* Text to type.  cp_len comes back as how much was taken. */
struct conspaste {
	short	cp_len;
	char	cp_text[128];
};

#define	CONS_MOUSE	_IOWR('c', 1, struct consmouse)
#define	CONS_ROW	_IOWR('c', 2, struct consrow)
#define	CONS_PASTE	_IOWR('c', 3, struct conspaste)

#endif
