/*
 * The table the boot program passes to the kernel.  It says where the
 * boot program loaded each of the kernel's segments.  The diskette's
 * boot sector holds the table in its own code (../i286stand/fdboot.s).
 * /boot builds one (../i286stand/boot.c).  docs/boot.md describes it.
 *
 * The flags come last, with their complement, as the PDP-11's boot
 * program passes them.  The kernel ignores flags without the right
 * complement, so an older /boot, whose table ends before them, can start
 * this kernel.
 */
#define	BOOTMAGIC	0x0286
#define	BOOTNSEG	16

struct bootseg {
	unsigned short	bs_para;	/* load address: real-mode segment */
	unsigned short	bs_nsect;	/* sectors read */
	unsigned short	bs_limit;	/* size in memory, less one */
	unsigned short	bs_type;	/* 1 code, 2 data */
};

struct bootinfo {
	unsigned short	bi_magic;
	unsigned short	bi_nseg;	/* number of segments */
	unsigned short	bi_eseg;	/* entry point: segment, from 1 */
	unsigned short	bi_eoff;	/*		offset */
	unsigned short	bi_dseg;	/* data segment, from 1 */
	unsigned short	bi_drive;	/* BIOS drive number */
	unsigned short	bi_rdsect;	/* a RAM disk image on that drive: */
	unsigned short	bi_rdsize;	/*   first sector and sector count.
					   If there is no first sector, the
					   boot program has already loaded
					   the image above 1M */
	unsigned short	bi_root;	/* the device the kernel was loaded
					   from, as a kernel dev_t, or 0 if
					   the boot program cannot tell */
	struct bootseg	bi_seg[BOOTNSEG];
	unsigned short	bi_howto;	/* the options typed: RB_ flags
					   (../h/reboot.h) */
	unsigned short	bi_howtochk;	/* ~bi_howto */
};

#ifdef KERNEL
extern struct bootinfo	bootinfo;
extern unsigned short	basemem;	/* K of memory below 640K */
extern unsigned short	extmem;		/* K of memory above 1M */
#endif
