/*
 * The <sgtty.h> that nroff reads when the build makes an nroff for the
 * build host (tools/build/host.mk).  Linux has no struct sgttyb, which
 * holds a terminal's modes.  nroff changes those when it writes to a
 * terminal, and the build has it write to files, so here gtty and stty
 * only say that there is no terminal.
 */
struct sgttyb {
	char	sg_ispeed;
	char	sg_ospeed;
	char	sg_erase;
	char	sg_kill;
	short	sg_flags;
};

#define	ECHO		010
#define	gtty(fd, modes)	(-1)
#define	stty(fd, modes)	(-1)
