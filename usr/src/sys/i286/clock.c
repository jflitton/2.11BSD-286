/*
 * The clocks.  Channel 0 of the 8254 timer gives the tick on IRQ 0.
 * The battery-backed clock chip gives the date.
 */
#include "param.h"
#include "../machine/frame.h"
#include "systm.h"
#include "kernel.h"

#define	TIMER0		0x40		/* channel 0's counter */
#define	TIMER_MODE	0x43
#define	TIMER_RATE	1193182L	/* counts per second */
#define	TIMER_SQWAVE	0x36		/* channel 0, both bytes, mode 3 */

#define	PORTB		0x61		/* the system's control port B */
#define	PB_IRQ0		0x80		/* Micro Channel: drop IRQ 0 */

#define	RTC_ADDR	0x70		/* selects a clock chip register */
#define	RTC_DATA	0x71
#define	RTC_SEC		0
#define	RTC_MIN		2
#define	RTC_HOUR	4
#define	RTC_WDAY	6		/* 1 is Sunday */
#define	RTC_DAY		7
#define	RTC_MONTH	8
#define	RTC_YEAR	9
#define	RTC_STATA	10
#define	RTC_UIP		0x80		/* update in progress: wait */
#define	RTC_STATB	11
#define	RTC_SET		0x80		/* the chip leaves its registers alone */

/*
 * The time has been adjusted since the clock chip was last set
 * (adjtime, kern_time.c).  boot then sets the chip (machdep.c).
 */
int	todrstale;

static	char dmsize[12] =
    { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

static int clkintr();

clkstart()
{
	clkset();
	setirq(0, IPL_CLOCK, clkintr, 0);
	enable();		/* for the first time since the BIOS */
}

/*
 * Set channel 0 to count hz ticks a second.
 */
clkset()
{
	register u_int count = TIMER_RATE / hz;

	outb(TIMER_MODE, TIMER_SQWAVE);
	outb(TIMER0, count);
	outb(TIMER0, count >> 8);
}

/*
 * Whether channel 0 has started its count again since the last call,
 * which in mode 3 it does twice each tick.  For a wait with interrupts
 * off (machdep.c).
 */
clkreloaded()
{
	static u_int last;
	register u_int now;

	outb(TIMER_MODE, 0);		/* latch channel 0's count */
	now = inb(TIMER0);
	now |= inb(TIMER0) << 8;
	if (now > last) {
		last = now;
		return (1);
	}
	last = now;
	return (0);
}

/*
 * tf is the frame of the code the clock interrupted.  It is 0 if the
 * tick was deferred, which only the kernel can do.  If the kernel was
 * interrupted at level 0, it was either idle (idle(), mch_trap.s) or
 * running a system call for a process.  gatherstats tells these two
 * apart (noproc).  At a higher level the kernel was busy with a device.
 *
 * A Micro Channel machine holds the clock's request until the kernel
 * drops it through port B.  Linux (time.c) and NetBSD (clock.c) do the
 * same.  intr (machdep.c) keeps the line masked until this returns.
 */
static
clkintr(arg, tf)
	int arg;
	register struct trapframe *tf;
{
	extern int intrcpl;
	extern u_short mcabus;

	if (mcabus)
		outb(PORTB, inb(PORTB) | PB_IRQ0);
	if (tf == 0)
		hardclock(0, 0);
	else if (USERMODE(tf->tf_cs))
		hardclock(tf->tf_ip, CLK_USER | CLK_BASE);
	else
		hardclock(tf->tf_ip, intrcpl == 0 ? CLK_BASE : 0);
}

static
rtc(reg)
	int reg;
{
	register int v;

	outb(RTC_ADDR, reg);
	v = inb(RTC_DATA);
	return ((v >> 4) * 10 + (v & 15));	/* the chip counts in BCD */
}

/*
 * Read the clock chip.  Return the time in seconds since 1970, or 0 if
 * the chip's date makes no sense.  The chip is assumed to keep
 * Greenwich time.
 */
time_t
toyclk()
{
	register int i, year;
	int month, day;
	long t;

	for (i = 0; i < 10000; i++) {
		outb(RTC_ADDR, RTC_STATA);
		if ((inb(RTC_DATA) & RTC_UIP) == 0)
			break;
	}
	year = rtc(RTC_YEAR);
	month = rtc(RTC_MONTH);
	day = rtc(RTC_DAY);
	year += year < 70 ? 2000 : 1900;
	if (month < 1 || month > 12 || day < 1 || day > 31)
		return (0);
	t = 0;
	for (i = 1970; i < year; i++)
		t += (i % 4) == 0 ? 366 : 365;
	for (i = 1; i < month; i++) {
		t += dmsize[i - 1];
		if (i == 2 && (year % 4) == 0)
			t++;
	}
	t += day - 1;
	t = t * 24 + rtc(RTC_HOUR);
	t = t * 60 + rtc(RTC_MIN);
	t = t * 60 + rtc(RTC_SEC);
	return (t);
}

static
rtcput(reg, v)
	int reg, v;
{
	outb(RTC_ADDR, reg);
	outb(RTC_DATA, (v / 10) << 4 | v % 10);
}

/*
 * Set the clock chip from the system's time, in Greenwich time as
 * toyclk reads it.  settimeofday calls this, and boot does if adjtime
 * has moved the time since.  The fields and their order are NetBSD's
 * (rtc_set_ymdhms): the chip is told to leave its registers alone
 * while the seconds, minutes, hours, day of the week, day, month and
 * two-digit year are written.
 *
 * The century is not written.  It is not one of the chip's registers
 * but a byte of the CMOS memory, at 0x32 on an AT and 0x37 on a PS/2,
 * and the other of the two holds something else.  toyclk does not
 * read it either.
 */
resettodr()
{
	register int year, month;
	register u_int days;
	int s, b, n;
	long t, secs;

	s = splhigh();
	t = time.tv_sec;
	splx(s);
	days = t / 86400L;
	secs = t % 86400L;
	n = (days + 4) % 7;		/* 1 January 1970 was a Thursday */
	for (year = 1970; days >= (year % 4 == 0 ? 366 : 365); year++)
		days -= year % 4 == 0 ? 366 : 365;
	for (month = 0; ; month++) {
		b = dmsize[month];
		if (month == 1 && year % 4 == 0)
			b++;
		if (days < b)
			break;
		days -= b;
	}

	s = splhigh();
	outb(RTC_ADDR, RTC_STATB);
	b = inb(RTC_DATA);
	outb(RTC_ADDR, RTC_STATB);
	outb(RTC_DATA, b | RTC_SET);
	rtcput(RTC_SEC, (int)(secs % 60));
	rtcput(RTC_MIN, (int)(secs / 60 % 60));
	rtcput(RTC_HOUR, (int)(secs / 3600));
	rtcput(RTC_WDAY, n + 1);
	rtcput(RTC_DAY, days + 1);
	rtcput(RTC_MONTH, month + 1);
	rtcput(RTC_YEAR, year % 100);
	outb(RTC_ADDR, RTC_STATB);
	outb(RTC_DATA, b & ~RTC_SET);
	todrstale = 0;
	splx(s);
}
