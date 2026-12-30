/*
 * Copyright (c) 1982, 1986, 1988 Regents of the University of California.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms are permitted
 * provided that this notice is preserved and that due credit is given
 * to the University of California at Berkeley. The name of the University
 * may not be used to endorse or promote products derived from this
 * software without specific prior written permission. This software
 * is provided ``as is'' without express or implied warranty.
 *
 *	@(#)mbuf.h	7.8.3 (2.11BSD) 2026/7/16
 */

/*
 * The default values for NMBUFS and NMBCLUSTERS (160 and 12 respectively)
 * result in approximately 32K bytes of buffer memory being allocated to
 * the network.  Taking into account the other data used by the network,
 * this leaves approximately 8K bytes free, so the formula is roughly:
 *
 * (NMBUFS / 8) + NMBCLUSTERS < 40
 *
 * That formula is the PDP-11's, whose network shares its data space.
 * On the 286 the network has a 64K segment to itself (docs/network.md).
 * The mbufs, the clusters and about 6K of the network's variables must
 * fit in it:
 *
 * (NMBUFS / 8) + NMBCLUSTERS < 57
 */
#ifdef i286
#define	NMBUFS		256			/* number of mbufs */
#else
#define	NMBUFS		170			/* number of mbufs */
#endif
#define	MSIZE		128			/* size of an mbuf */

#if CLBYTES > 1024
#define	MCLBYTES	1024
#define	MCLSHIFT	10
#define	MCLOFSET	(MCLBYTES - 1)
#else
#define	MCLBYTES	CLBYTES
#define	MCLSHIFT	CLSHIFT
#define	MCLOFSET	CLOFSET
#endif

#define	MMINOFF		8			/* mbuf header length */
#define	MTAIL		2
#define	MMAXOFF		(MSIZE-MTAIL)		/* offset where data ends */
#define	MLEN		(MSIZE-MMINOFF-MTAIL)	/* mbuf data length */
#ifdef i286
#define	NMBCLUSTERS	20
#else
#define	NMBCLUSTERS	12
#endif
#define	NMBPCL		(CLBYTES/MSIZE)		/* # mbufs per cluster */

/*
 * Macros for type conversion
 */

/* network cluster number to virtual address, and back */
#define	cltom(x) ((struct mbuf *)((int)mbutl + ((x) << MCLSHIFT)))
#define	mtocl(x) (((int)x - (int)mbutl) >> MCLSHIFT)

/* address in mbuf to mbuf head */
#define	dtom(x)		((struct mbuf *)((int)x & ~(MSIZE-1)))

/* mbuf head, to typed data */
#define	mtod(x,t)	((t)((int)(x) + (x)->m_off))

struct mbuf {
	struct	mbuf *m_next;		/* next buffer in chain */
	u_short	m_off;			/* offset of data */
	short	m_len;			/* amount of data in this mbuf */
	short	m_type;			/* mbuf type (0 == free) */
	u_char	m_dat[MLEN];		/* data storage */
	struct	mbuf *m_act;		/* link in higher-level mbuf list */
};

/* mbuf types */
#define	MT_FREE		0	/* should be on free list */
#define	MT_DATA		1	/* dynamic (data) allocation */
#define	MT_HEADER	2	/* packet header */
#define	MT_SOCKET	3	/* socket structure */
#define	MT_PCB		4	/* protocol control block */
#define	MT_RTABLE	5	/* routing tables */
#define	MT_HTABLE	6	/* IMP host tables */
#define	MT_ATABLE	7	/* address resolution tables */
#define	MT_SONAME	8	/* socket name */
#define	MT_ZOMBIE	9	/* zombie proc status */
#define	MT_SOOPTS	10	/* socket options */
#define	MT_FTABLE	11	/* fragment reassembly header */
#define	MT_RIGHTS	12	/* access rights */
#define	MT_IFADDR	13	/* interface address */
#define	NMBTYPES	16

/* flags to m_get */
#define	M_DONTWAIT	0
#define	M_WAIT		1
#define	M_DONTWAITLONG	2

/* flags to m_pgalloc */
#define	MPG_MBUFS	0		/* put new mbufs on free list */
#define	MPG_CLUSTERS	1		/* put new clusters on free list */
#define	MPG_SPACE	2		/* don't free; caller wants space */

/* length to m_copy to copy all */
#define	M_COPYALL	077776

/*
 * 80286: The network cannot free an mbuf without having one.  What a
 * connection has sent is freed when the acknowledgement comes in, and
 * that is a packet, which needs an mbuf itself.  So connections that make
 * no progress, because the other end or the process has stopped reading,
 * must not be able to hold all of the mbufs.  As fewer are free, less is
 * given out.  These are the numbers of free mbufs:
 *
 * below MBSHORT  a connection may hold only its share of them (sbshare),
 *		  of what it has to send (sosendmbufs) and of what has
 *		  come in for a process that does not read (sbrefuse).
 *		  The other end may send only one segment until the
 *		  process reads it (tcp_output).  A connection that no
 *		  process has open any more, and whose other end takes
 *		  nothing, is dropped sooner (tcp_timers).
 * below MBNOCONN new connections from other machines are refused
 *		  (sonewconn).  This machine can still open its own.
 * below MBKEEP	  a process gets none to send with, nor a new socket.
 *		  These are for packets coming in, and the answers.
 */
#define	mbfree		mbstat.m_mtypes[MT_FREE]
#define	MBSHORT		(NMBUFS / 2)
#define	MBNOCONN	(MBKEEP * 2)
#define	MBKEEP		(NMBUFS / 16)

/*
 * m_pullup will pull up additional length if convenient;
 * should be enough to hold headers of second-level and higher protocols. 
 */
#define	MPULL_EXTRA	32

/*
 * True if MGET's caller was at splnet or below.  Such a caller may wait
 * a little longer.  The PDP-11 tests the priority in its PS.  The 286
 * tests the level that splimp returned.
 */
#ifdef i286
#define	MGETLOW(ms)	((ms) <= IPL_NET)
#else
#define	MGETLOW(ms)	(((ms)&0340) <= 0100)
#endif

#define	MGET(m, i, t) \
	{ int ms = splimp(); \
	  if ((m)=mfree) \
		{ if ((m)->m_type != MT_FREE) panic(mgetStr); (m)->m_type = t; \
		  mbstat.m_mtypes[MT_FREE]--; mbstat.m_mtypes[t]++; \
		  mfree = (m)->m_next; (m)->m_next = 0; \
		  (m)->m_off = MMINOFF; } \
	  else \
		(m) = m_more((MGETLOW(ms) && (i==M_DONTWAIT)) ? M_DONTWAITLONG : i, t); \
	  splx(ms); }

/*
 * Mbuf page cluster macros.
 * MCLALLOC allocates mbuf page clusters.
 * Note that it works only with a count of 1 at the moment.
 * MCLGET adds such clusters to a normal mbuf.
 * m->m_len is set to MCLBYTES upon success, and to MLEN on failure.
 * MCLFREE frees clusters allocated by MCLALLOC.
 */
#if !defined(pdp11) && !defined(i286)
#define	MCLALLOC(m, i) \
	{ int ms = splimp(); \
	  if (mclfree == 0) \
		(void)m_clalloc((i), MPG_CLUSTERS, M_DONTWAIT); \
	  if ((m)=mclfree) \
	     {++mclrefcnt[mtocl(m)];mbstat.m_clfree--;mclfree = (m)->m_next;} \
	  splx(ms); }
#else
#define	MCLALLOC(m, i) \
	{ int ms = splimp(); \
	  if ((m)=mclfree) \
	     {++mclrefcnt[mtocl(m)];mbstat.m_clfree--;mclfree = (m)->m_next;} \
	  splx(ms); }
#endif
#define	M_HASCL(m)	((m)->m_off >= MSIZE)
#define	MTOCL(m)	((struct mbuf *)(mtod((m), int) &~ MCLOFSET))

#define	MCLGET(m) \
	{ struct mbuf *p; \
	  MCLALLOC(p, 1); \
	  if (p) { \
		(m)->m_off = (int)p - (int)(m); \
		(m)->m_len = MCLBYTES; \
	  } else \
		(m)->m_len = MLEN; \
	}
#define	MCLFREE(m) { \
	if (--mclrefcnt[mtocl(m)] == 0) \
	    { (m)->m_next = mclfree;mclfree = (m);mbstat.m_clfree++;} \
	}
#define	MFREE(m, n) \
	{ int ms = splimp(); \
	  if ((m)->m_type == MT_FREE) panic(mfreeStr); \
	  mbstat.m_mtypes[(m)->m_type]--; mbstat.m_mtypes[MT_FREE]++; \
	  (m)->m_type = MT_FREE; \
	  if (M_HASCL(m)) { \
		(n) = MTOCL(m); \
		MCLFREE(n); \
	  } \
	  (n) = (m)->m_next; (m)->m_next = mfree; \
	  (m)->m_off = 0; (m)->m_act = 0; mfree = (m); \
	  splx(ms); \
	  if (m_want) { \
		  m_want = 0; \
		  WAKEUP((caddr_t)&mfree); \
	  } \
	}

/*
 * Mbuf statistics.
 */
struct mbstat {
	u_short	m_mbufs;	/* mbufs obtained from page pool */
	u_short	m_clusters;	/* clusters obtained from page pool */
	u_short	m_space;	/* interface pages obtained from page pool */
	u_short	m_clfree;	/* free clusters */
	u_short	m_drops;	/* times failed to find space */
	u_short m_wait;		/* times waited for space */
	u_short m_drain;	/* times drained protocols for space */
	u_short	m_mtypes[NMBTYPES];	/* type specific mbuf allocations */
};

#ifdef	SUPERVISOR
extern	struct	mbuf *mbutl;		/* virtual address of net free mem */
extern struct	mbstat mbstat;
extern int	nmbclusters;
extern struct	mbuf *mfree, *mclfree;
extern char	mclrefcnt[NMBCLUSTERS + 1];
extern int	m_want;
extern int	mbwanted;		/* 80286: see sosendmbufs() */
struct	mbuf *m_get(),*m_getclr(),*m_free(),*m_more(),*m_copy(),*m_pullup();

/*
 * These are defined in uipc_mbuf.c
 * 
 * Each MGET() used 5 bytes of D space for the panic string.  Each MFREE()
 * used 6 bytes.
*/
extern	char	mgetStr[], mfreeStr[];

#if !defined(pdp11) && !defined(i286)
caddr_t	m_clalloc();
#endif
#endif
