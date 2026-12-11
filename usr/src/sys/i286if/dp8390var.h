/*
 * What dp8390.c, the DP8390's own driver, shares with the drivers of the
 * cards built round one: if_ne.c and if_ec.c.  The card's driver finds
 * the card and fills in a dp_softc, with routines that move data between
 * the host and the card's buffer memory.  dp8390.c does the rest.
 */

struct	dp_softc {
	struct	arpcom ds_ac;		/* Ethernet common part */
#define	ds_if	ds_ac.ac_if		/* network-visible interface */
#define	ds_addr	ds_ac.ac_enaddr		/* station address */
	int	ds_port;		/* the controller's first register */
	char	ds_irq;
	u_char	ds_dcr;			/* data configuration */
	u_char	ds_flags;		/* the card's driver's own */
	u_char	ds_tx;			/* first page of the transmit buffer */
	u_char	ds_pstart;		/* the receive ring's first page, */
	u_char	ds_pstop;		/*   and the page after its last */
	u_char	ds_next;		/* page of the next frame to read */
	char	ds_oactive;		/* a frame is being sent */
	char	ds_txtime;		/* seconds the send has taken */
	char	ds_lost;		/* watchdogs in a row that found work */
	u_int	ds_sel;			/* the card's driver's own */
	/*
	 * ds_read reads n bytes at addr in the card's memory into buf.
	 * ds_put copies a frame, and pads it to Ethernet's minimum, into
	 * the transmit buffer; frees the mbufs; and returns the length to
	 * send, or -1 if the card did not take the frame.
	 */
	void	(*ds_read)(struct dp_softc *sc, u_int addr,
		    char ANYSPACE *buf, int n);
	int	(*ds_put)(struct dp_softc *sc, struct mbuf *m);
};

#define	DP_TXPAGES	6		/* the transmit buffer: 1536 bytes */
#define	DP_SPIN		10000		/* reads of a register: 10 ms or more */
#define	DCR_SET		(DCR_FT1|DCR_LS)	/* and DCR_WTS for 16 bits */

void	dp_wait(int port, int n);
void	dp_quiet(int port, int dcr);
void	dp_attach(struct dp_softc *sc, char *name, int unit, int (*init)(),
	    int (*watch)());
void	dp_init(struct dp_softc *sc);
void	dp_intr(struct dp_softc *sc);
void	dp_watch(struct dp_softc *sc);
