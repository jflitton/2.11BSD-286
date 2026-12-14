/*
 * The PS/2 mouse, on the keyboard controller's second port, as
 * /dev/psm0.  Reading /dev/psm0 gives the mouse's packets as the mouse
 * sends them, three bytes each: the buttons and the moves' signs, the move
 * to the right, then the move up (psm(4)).  moused(8) reads them.
 *
 * The controller's two ports share its data register.  A byte from the
 * mouse comes with the status bit KBS_AUX set, and raises interrupt 12
 * instead of 1.  kbd.c's interrupt handler takes both interrupts, and
 * passes the mouse's bytes to psmbyte.  The mouse sends nothing until
 * the device is opened, and stops when it is closed.
 *
 * The mouse answers each command with an acknowledgement, which it may
 * put in the middle of a packet, and which starts the packet over.  The
 * first byte of a packet always has bit 3 set.  A byte that should be a
 * packet's first and lacks it is thrown away, until the bytes are in
 * step again.
 */
#include "psm.h"
#if NPSM > 0
#include "param.h"
#include "systm.h"
#include "user.h"
#include "proc.h"
#include "file.h"
#include "inode.h"
#include "uio.h"

#define	KBD_DATA	0x60
#define	KBD_STAT	0x64	/* status; written, a command */
#define	KBS_OBF		0x01	/* a byte is waiting */
#define	KBS_IBF		0x02	/* the last byte written has not been taken */
#define	KBS_AUX		0x20	/* the waiting byte is the mouse's */
#define	PSM_IRQ		12

/* The controller's commands. */
#define	KBC_READCMD	0x20	/* the command byte comes on KBD_DATA */
#define	KBC_WRITECMD	0x60	/* the command byte follows on KBD_DATA */
#define	KBC_AUXOFF	0xA7	/* the mouse's port off */
#define	KBC_AUXON	0xA8	/*   and on */
#define	KBC_KBDOFF	0xAD	/* the keyboard's port off */
#define	KBC_KBDON	0xAE	/*   and on */
#define	KBC_TOAUX	0xD4	/* the byte that follows is the mouse's */

/* The command byte's bits. */
#define	CMD_AUXINT	0x02	/* interrupt 12 for the mouse's bytes */
#define	CMD_AUXOFF	0x20	/* the mouse's port is off */

/* The mouse's commands, and its answer. */
#define	PSM_ENABLE	0xF4	/* send packets */
#define	PSM_DISABLE	0xF5	/* stop */
#define	PSM_DEFAULTS	0xF6	/* 100 packets a second at most, 4 counts
				   a millimetre */
#define	PSM_ACK		0xFA

#define	PSM_SYNC	0x08	/* set in a packet's first byte */
#define	PSMBUF		48	/* 16 packets */
#define	PSMPRI		(PZERO + 1)

static	u_char psmbuf[PSMBUF];	/* the packets not yet read */
static	u_char psmin, psmout;	/* where the next byte goes, and comes from */
static	u_char psmcc;		/* bytes in psmbuf */
static	u_char pkt[3];		/* the packet coming in */
static	u_char npkt;		/* its bytes so far */
static	u_char psmacks;		/* acknowledgements to come */
static	char psmfound, psmisopen, psmwait;
static	char psmcoll;		/* two processes are selecting */
static	struct proc *psmsel;	/* the process selecting */
int	kbdintr();
extern	u_short biosmouse;	/* the BIOS found a mouse (mch_start.s) */

/* Wait until the controller can take a byte. */
static
kbcready()
{
	register int timo;

	for (timo = 10000; timo > 0; timo--)
		if ((inb(KBD_STAT) & KBS_IBF) == 0)
			break;
}

static
kbccmd(c)
	int c;
{
	kbcready();
	outb(KBD_STAT, c);
}

/* Send a byte to the mouse. */
static
psmsend(c)
	int c;
{
	kbccmd(KBC_TOAUX);
	kbcready();
	outb(KBD_DATA, c);
}

/*
 * Wait for a byte from the mouse (aux 1) or the controller (aux 0), at
 * attach, before interrupts can bring it.  Returns -1 if none comes.  aux
 * -1 takes the first byte that comes.  A key pressed before the
 * keyboard's port went off goes to the keyboard's code, which may be
 * waiting for the keyboard to acknowledge its lights.
 */
static
kbcpoll(aux)
	int aux;
{
	register int st, c;
	long timo;

	for (timo = 100000L; timo > 0; timo--) {
		st = inb(KBD_STAT);
		if ((st & KBS_OBF) == 0)
			continue;
		c = inb(KBD_DATA);
		if ((st & KBS_AUX) == 0 && aux != 0)
			kbdbyte(c);
		if (aux < 0 || ((st & KBS_AUX) != 0) == aux)
			return (c);
	}
	return (-1);
}

/* The controller's command byte. */
static
kbcgetcmd()
{
	kbccmd(KBC_READCMD);
	return (kbcpoll(0));
}

static
kbcsetcmd(cmd)
	int cmd;
{
	kbccmd(KBC_WRITECMD);
	kbcready();
	outb(KBD_DATA, cmd);
}

/*
 * Find the mouse when the system starts, if the BIOS found one: as in
 * Linux 2.0, the BIOS's equipment word says (mch_start.s).  An AT's BIOS
 * never sets that bit, and an AT's controller has no mouse port.  kbd.c
 * calls this before it sets the keyboard's lights, because the
 * keyboard's acknowledgements would be taken for the controller's
 * answers.  The keyboard's port is off meanwhile, so that no keystroke
 * is taken for an answer either.  The probe checks two things.  First, a
 * controller with a mouse port shows the port off and on in its command
 * byte as the port is turned off and on; an AT's controller has no such
 * port, and a byte sent to that port would go to the keyboard.  Second,
 * the mouse must acknowledge a command.
 */
psmprobe()
{
	register int cmd;
	int s, port = 0, found = 0;

	if (!biosmouse)
		return;
	s = spltty();
	kbccmd(KBC_KBDOFF);
	while (inb(KBD_STAT) & KBS_OBF)		/* what came before */
		(void) kbcpoll(-1);
	cmd = kbcgetcmd();
	if (cmd < 0)
		goto out;
	kbccmd(KBC_AUXOFF);
	if ((kbcgetcmd() & CMD_AUXOFF) == 0)
		goto out;
	kbccmd(KBC_AUXON);
	if (kbcgetcmd() & CMD_AUXOFF)
		goto out;
	port = 1;
	psmsend(PSM_DISABLE);		/* in case the BIOS enabled it */
	if (kbcpoll(1) != PSM_ACK)
		goto out;
	psmsend(PSM_DEFAULTS);
	(void) kbcpoll(1);
	found = 1;
out:
	if (port)		/* the mouse's port on, or off if no mouse */
		kbcsetcmd(found ? cmd & ~CMD_AUXOFF | CMD_AUXINT :
		    cmd & ~CMD_AUXINT | CMD_AUXOFF);
	kbccmd(KBC_KBDON);
	if (found) {
		setirq(PSM_IRQ, IPL_TTY, kbdintr, 0);
		psmfound = 1;
	}
	splx(s);
}

/* Say whether the mouse was found (called from machdep.c). */
psmattach()
{
	if (psmfound)
		printf("psm0 irq %d\n", PSM_IRQ);
}

/*ARGSUSED*/
psmopen(dev, flag)
	dev_t dev;
	int flag;
{
	int s;

	if (minor(dev) != 0 || !psmfound)
		return (ENXIO);
	if (psmisopen)
		return (EBUSY);
	s = spltty();
	psmisopen = 1;
	psmin = psmout = psmcc = npkt = 0;
	psmacks++;
	psmsend(PSM_ENABLE);
	splx(s);
	return (0);
}

/*ARGSUSED*/
psmclose(dev, flag)
	dev_t dev;
	int flag;
{
	int s;

	s = spltty();
	psmacks++;
	psmsend(PSM_DISABLE);
	psmisopen = 0;
	splx(s);
	return (0);
}

/*ARGSUSED*/
psmread(dev, uio, flag)
	dev_t dev;
	register struct uio *uio;
	int flag;
{
	register int i;
	int s, error = 0;
	char buf[3];

	s = spltty();
	while (psmcc == 0) {
		if (flag & IO_NDELAY) {
			splx(s);
			return (EWOULDBLOCK);
		}
		psmwait = 1;
		sleep((caddr_t)psmbuf, PSMPRI);
	}
	while (psmcc >= 3 && uio->uio_resid >= 3 && !error) {
		for (i = 0; i < 3; i++) {
			buf[i] = psmbuf[psmout];
			if (++psmout == PSMBUF)
				psmout = 0;
		}
		psmcc -= 3;
		splx(s);
		error = uiomove(buf, 3, uio);
		s = spltty();
	}
	splx(s);
	return (error);
}

/*ARGSUSED*/
psmselect(dev, rw)
	dev_t dev;
	int rw;
{
	int s;

	if (rw != FREAD)
		return (0);
	s = spltty();
	if (psmcc) {
		splx(s);
		return (1);
	}
	if (psmsel && psmsel->p_wchan == (caddr_t)&selwait)
		psmcoll = 1;
	else
		psmsel = u.u_procp;
	splx(s);
	return (0);
}

/*
 * A byte from the mouse, from kbd.c's interrupt handler.  A packet is
 * kept only once all three of its bytes are in.  When there is no room
 * for the packet, the packet is lost.
 */
psmbyte(c)
	register int c;
{
	register int i;

	if (psmacks && c == PSM_ACK) {
		psmacks--;
		npkt = 0;
		return;
	}
	if (!psmisopen || npkt == 0 && (c & PSM_SYNC) == 0)
		return;
	pkt[npkt++] = c;
	if (npkt < 3)
		return;
	npkt = 0;
	if (psmcc > PSMBUF - 3)
		return;
	for (i = 0; i < 3; i++) {
		psmbuf[psmin] = pkt[i];
		if (++psmin == PSMBUF)
			psmin = 0;
	}
	psmcc += 3;
	if (psmwait) {
		psmwait = 0;
		wakeup((caddr_t)psmbuf);
	}
	if (psmsel) {
		selwakeup(psmsel, (long)psmcoll);
		psmsel = 0;
		psmcoll = 0;
	}
}
#endif
