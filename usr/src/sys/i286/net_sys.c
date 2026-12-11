/*
 * The network's side of its interface with the kernel: network
 * start-up, the network's software interrupt, the routines the network
 * keeps its own copies of, and the entry points the kernel calls that
 * move data between the kernel's stack and mbufs.  This file is compiled
 * with the rest of the network, with its own data segment
 * (docs/network.md, net_mac.h).  It does the job of the PDP-11's
 * sys_net.c, without the UNIBUS parts.
 */

#include "param.h"
#include "user.h"
#include "uio.h"
#include "mbuf.h"
#include "socket.h"
#include "socketvar.h"
#include "protosw.h"
#include "domain.h"
#include "ioctl.h"
#include "stat.h"
#include "file.h"

#include "../net/if.h"
#include "../net/netisr.h"

#include "loop.h"
#include "ep.h"
#include "ec.h"
#include "ne.h"
#include "sl.h"

int	soaccept(), sogetnam(), sogetpeer(), putchar();

int	hz;			/* copy of the kernel's, set by NETSETHZ */

void
netsethz(ticks)
	int ticks;
{
	hz = ticks;
}

/*
 * The I/O ports the Ethernet drivers have taken, so that one driver's
 * probe leaves another's card alone.
 */
static struct ifport {
	int	ip_port, ip_n;
} ifports[8];

int
portbusy(int port, int n)
{
	register struct ifport *ip;

	for (ip = ifports; ip < &ifports[8] && ip->ip_n; ip++)
		if (port < ip->ip_port + ip->ip_n && ip->ip_port < port + n)
			return (1);
	return (0);
}

void
portclaim(int port, int n)
{
	register struct ifport *ip;

	for (ip = ifports; ip < &ifports[8]; ip++)
		if (ip->ip_n == 0) {
			ip->ip_port = port;
			ip->ip_n = n;
			return;
		}
}

/*
 * Called once by the kernel as it starts (init_main.c).  The Ethernet
 * cards are looked for in this order: the 3C509, which is found without
 * touching any card's ports; then the 3C503, whose probe only reads
 * until it has seen the card's gate array; then the NE1000 and NE2000,
 * whose probe writes to the ports it tries.
 */
netstart()
{
	register int s, n = 0;

	mbinit();
#if NLOOP > 0
	printf("attaching lo0\n");
	loattach();
#endif
#if NEP > 0
	n += epattach();
#endif
#if NEC > 0
	n += ecattach();
#endif
#if NNE > 0
	n += neattach();
#endif
#if NEP + NEC + NNE > 0
	if (n == 0)
		printf("no Ethernet card found\n");
#endif
#if NSL > 0
	slattach();
#endif
	s = splimp();
	ifinit();
	domaininit();			/* must follow interfaces */
	splx(s);
}

/*
 * The network's software interrupt.  setsoftnet requests it, and
 * spllower (machdep.c) runs it at splnet.  It services the input queues
 * of the protocols that the interfaces have put packets on.  From the
 * PDP-11's net_trap.s.
 */
netintr()
{
	register int bits, s;

	for (;;) {
		s = splhigh();
		bits = netisr;
		netisr = 0;
		splx(s);
		if (bits == 0)
			break;
#if NSL > 0
		if (bits & (1 << NETISR_SL))	/* first: it schedules IP */
			slintr();
#endif
#ifdef INET
		if (bits & (1 << NETISR_IP))
			ipintr();
#endif
		if (bits & (1 << NETISR_RAW))	/* last: the others schedule it */
			rawintr();
	}
}

#if NSL > 0
/*
 * locc, the VAX instruction, for if_sl.c.  Of the size characters at
 * str, return how many are left counting from the first one equal to c,
 * or 0 if there is none.  The PDP-11's network has it in assembly
 * (net_xxx.s).
 */
locc(c, size, str)
	int c;
	register u_int size;
	register u_char *str;
{
	for (; size; size--)
		if (*str++ == (u_char)c)
			break;
	return (size);
}
#endif

/*
 * Panic is called on fatal errors.  It prints "net panic: mesg" and
 * then calls the kernel entry netcrash() to bring down the net.
 */
panic(s)
	register char *s;
{
	printf("net panic: %s\n", s);
	NETCRASH();
	/* NOTREACHED */
}

/*
 * uiomove for the network.  The uio belongs to a system call and is on
 * the kernel's stack.  cp is in the network's data.  The process
 * addresses are far, and copyin and copyout take far pointers for both
 * arguments.
 */
uiomove(cp, n, uio)
	caddr_t cp;
	u_int n;
	register struct uio KSPACE *uio;
{
	register struct iovec KSPACE *iov;
	register u_int cnt;
	int error;

	if (uio->uio_segflg != UIO_USERSPACE)
		panic("net uiomove");
	while (n && uio->uio_resid) {
		iov = (struct iovec KSPACE *)(int)uio->uio_iov;
		cnt = iov->iov_len;
		if (cnt == 0) {
			uio->uio_iov++;
			uio->uio_iovcnt--;
			continue;
		}
		if (cnt > n)
			cnt = n;
		if (uio->uio_rw == UIO_READ)
			error = copyout(cp, iov->iov_base, cnt);
		else
			error = copyin(iov->iov_base, cp, cnt);
		if (error)
			return (error);
		iov->iov_base += cnt;
		iov->iov_len -= cnt;
		uio->uio_resid -= cnt;
		uio->uio_offset += cnt;
		cp += cnt;
		n -= cnt;
	}
	return (0);
}

/*
 * Entry points for the kernel that take an mbuf the kernel built on its
 * stack, as the PDP-11's kernel does for a name (uipc_syscalls.c).  The
 * network's protocols cannot follow a pointer to the kernel's stack.  So
 * each entry point copies the mbuf to or from an mbuf of the network's
 * own around the real call.
 */
static struct mbuf *
kmcopyin(km, type)
	register struct mbuf KSPACE *km;
	int type;
{
	register struct mbuf *m;

	if (km == 0)
		return (0);
	m = m_get(M_WAIT, type);
	if (m == 0)
		return (0);
	m->m_len = km->m_len;
	bcopy((char KSPACE *)km + km->m_off, mtod(m, caddr_t),
	    (u_int)km->m_len);
	return (m);
}

static void
kmcopyout(m, km)
	register struct mbuf *m;
	register struct mbuf KSPACE *km;
{
	km->m_len = m->m_len;
	bcopy(mtod(m, caddr_t), (char KSPACE *)km + km->m_off,
	    (u_int)m->m_len);
}

ksobind(so, knam)
	struct socket *so;
	struct mbuf KSPACE *knam;
{
	register struct mbuf *nam;
	int error;

	if ((nam = kmcopyin(knam, MT_SONAME)) == 0)
		return (ENOBUFS);
	error = sobind(so, nam);
	m_freem(nam);
	return (error);
}

ksoconnect(so, knam)
	struct socket *so;
	struct mbuf KSPACE *knam;
{
	register struct mbuf *nam;
	int error;

	if ((nam = kmcopyin(knam, MT_SONAME)) == 0)
		return (ENOBUFS);
	error = soconnect(so, nam);
	m_freem(nam);
	return (error);
}

/*
 * For accept, and for getting the socket's own name or its peer's.  The
 * protocol fills in the mbuf, which is then copied to the kernel's.
 */
static
knameout(so, knam, f)
	struct socket *so;
	struct mbuf KSPACE *knam;
	int (*f)();
{
	register struct mbuf *nam;
	int error;

	if ((nam = m_getclr(M_WAIT, MT_SONAME)) == 0)
		return (ENOBUFS);
	error = (*f)(so, nam);
	kmcopyout(nam, knam);
	m_freem(nam);
	return (error);
}

ksoaccept(so, knam)
	struct socket *so;
	struct mbuf KSPACE *knam;
{
	return (knameout(so, knam, soaccept));
}

ksogetnam(so, knam)
	struct socket *so;
	struct mbuf KSPACE *knam;
{
	return (knameout(so, knam, sogetnam));
}

ksogetpeer(so, knam)
	struct socket *so;
	struct mbuf KSPACE *knam;
{
	return (knameout(so, knam, sogetpeer));
}

ksosetopt(so, level, optname, km)
	struct socket *so;
	int level, optname;
	struct mbuf KSPACE *km;
{
	register struct mbuf *m = 0;
	int error;

	if (km && (m = kmcopyin(km, MT_SOOPTS)) == 0)
		return (ENOBUFS);
	error = sosetopt(so, level, optname, m);
	if (m)
		m_freem(m);
	return (error);
}

ksosend(so, knam, uio, flags, krights)
	struct socket *so;
	struct mbuf KSPACE *knam, KSPACE *krights;
	struct uio KSPACE *uio;
	int flags;
{
	register struct mbuf *nam = 0, *rights = 0;
	int error;

	if (knam && (nam = kmcopyin(knam, MT_SONAME)) == 0)
		return (ENOBUFS);
	if (krights && (rights = kmcopyin(krights, MT_RIGHTS)) == 0) {
		if (nam)
			m_freem(nam);
		return (ENOBUFS);
	}
	error = sosend(so, nam, uio, flags, rights);
	if (nam)
		m_freem(nam);
	if (rights)
		m_freem(rights);
	return (error);
}

/*
 * The kernel's buffer for an ioctl is IOCPARM_MASK+1 bytes on its stack
 * (sys_generic.c).  The command the kernel passes has lost its size,
 * which was in the command's high word.  The socket's own commands are
 * done here.  fset and fioctl also send these, with an int as the
 * buffer.  For an interface, route or protocol command, the whole
 * buffer is copied to a cluster and back.
 */
ksoo_ioctl(so, cmd, data)
	register struct socket *so;
	int cmd;
	register char KSPACE *data;	/* not caddr_t KSPACE: that would be
					   a based variable, not a pointer */
{
	register struct mbuf *m;
	int error;

	switch (cmd) {

	case FIONBIO:
		if (*(int KSPACE *)data)
			so->so_state |= SS_NBIO;
		else
			so->so_state &= ~SS_NBIO;
		return (0);

	case FIOASYNC:
		if (*(int KSPACE *)data)
			so->so_state |= SS_ASYNC;
		else
			so->so_state &= ~SS_ASYNC;
		return (0);

	case FIONREAD:
		*(long KSPACE *)data = so->so_rcv.sb_cc;
		return (0);

	case SIOCSPGRP:
		so->so_pgrp = *(int KSPACE *)data;
		return (0);

	case SIOCGPGRP:
		*(int KSPACE *)data = so->so_pgrp;
		return (0);

	case SIOCATMARK:
		*(int KSPACE *)data = (so->so_state&SS_RCVATMARK) != 0;
		return (0);
	}
	m = m_get(M_WAIT, MT_DATA);
	if (m == 0)
		return (u.u_error = ENOBUFS);
	MCLGET(m);
	if (m->m_len != MCLBYTES) {
		m_freem(m);
		return (u.u_error = ENOBUFS);
	}
	bcopy(data, mtod(m, caddr_t), IOCPARM_MASK + 1);
	error = soo_ioctl(so, cmd, mtod(m, caddr_t));
	bcopy(mtod(m, caddr_t), data, IOCPARM_MASK + 1);
	m_freem(m);
	return (error);
}

/*
 * The protocol may fill in more of the structure than soo_stat clears.
 * So the structure is built in a cleared mbuf and then copied out.
 */
ksoo_stat(so, ub)
	struct socket *so;
	struct stat KSPACE *ub;
{
	register struct mbuf *m;
	int error;

	if ((m = m_getclr(M_WAIT, MT_DATA)) == 0)
		return (ENOBUFS);
	error = soo_stat(so, mtod(m, struct stat *));
	bcopy(mtod(m, caddr_t), ub, sizeof (struct stat));
	m_freem(m);
	return (error);
}

/*
 * Copy the data in an mbuf from soreceive or sogetopt out to the
 * process.  Copy no more than *len bytes, and return in *len how many
 * were copied.
 */
netcopyout(m, to, len)
	struct mbuf *m;
	uaddr_t to;
	int KSPACE *len;
{
	if (*len > m->m_len)
		*len = m->m_len;
	return (copyout(mtod(m, caddr_t), to, *len));
}

/*
 * sysctl_int (kern_sysctl.c), for a network variable.  The lengths are
 * the kernel's, on its stack, and the buffers are the process's.
 */
sysctl_int(oldp, oldlenp, newp, newlen, valp)
	void __far *oldp;
	size_t KSPACE *oldlenp;
	void __far *newp;
	size_t newlen;
	int *valp;
{
	int error = 0;

	if (newp && newlen != sizeof(int))
		return (EINVAL);
	if (oldp)
		error = copyout(valp, oldp, MIN(sizeof(int), *oldlenp));
	if (error == 0 && newp)
		error = copyin(newp, valp, sizeof(int));
	*oldlenp = sizeof(int);
	return (error);
}

/*
 * printf for the network's messages, whose strings are in the network's
 * own data.  It passes one character at a time to the kernel's putchar.
 * From the PDP-11's sys_net.c, which took it from subr_prf.c.
 */
#define	TOCONS	0x1
#define	TOLOG	0x4

static void
pchar(c)
	int c;
{
	SKcall(putchar, sizeof(int) + sizeof(int) + sizeof(struct tty *),
	    c, TOCONS | TOLOG, (struct tty *)0);
}

static void
printn(n, b)
	long n;
	u_int b;
{
	char buf[12];
	register char KSPACE *cp = buf;
	register int offset = 0;

	if (n < 0)
		switch (b) {
		case 8:
		case 16:
			offset = b - 1;
			n++;
			break;
		case 10:
			pchar('-');
			n = -n;
			break;
		}
	do {
		*cp++ = "0123456789ABCDEF"[offset + n % b];
	} while (n = n / b);
	do
		pchar(*--cp);
	while (cp > buf);
}

/*
 * The arguments are read from the stack after fmt.  va_list is not used,
 * because its pointer would point into the network's data.
 */
printf(char *fmt, ...)
{
	register int c;
	register u_int KSPACE *adx = (u_int KSPACE *)&fmt + 1;
	u_int b;
	char *s;

	for (;;) {
		while ((c = *fmt++) != '%') {
			if (c == '\0')
				return;
			pchar(c);
		}
		c = *fmt++;
		switch (c) {
		case 'l':
			c = *fmt++;
			switch (c) {
			case 'x':
				b = 16;
				goto lnumber;
			case 'd':
				b = 10;
				goto lnumber;
			case 'o':
				b = 8;
				goto lnumber;
			default:
				pchar('%');
				pchar('l');
				pchar(c);
			}
			break;
		case 'X':
			b = 16;
			goto lnumber;
		case 'D':
			b = 10;
			goto lnumber;
		case 'O':
			b = 8;
lnumber:		printn(*(long KSPACE *)adx, b);
			adx += (sizeof(long) / sizeof(int)) - 1;
			break;
		case 'x':
			b = 16;
			goto number;
		case 'd':
		case 'u':
			b = 10;
			goto number;
		case 'o':
			b = 8;
number:			printn((long)*adx, b);
			break;
		case 'c':
			pchar(*adx);
			break;
		case 's':
			s = (char *)*adx;
			while (c = *s++)
				pchar(c);
			break;
		case '%':
			pchar(c);
			break;
		default:
			pchar('%');
			pchar(c);
			break;
		}
		adx++;
	}
}
