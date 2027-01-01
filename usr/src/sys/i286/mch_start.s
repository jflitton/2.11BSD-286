; Where the kernel starts.
;
; The boot program has loaded the kernel's segments and enters here in
; real mode (docs/boot.md):
;
;       DS      where the kernel's data segment was loaded
;       ES:SI   struct bootinfo: where every segment was loaded
;
; This code asks the BIOS how much memory there is, what display the
; machine has and what kind of bus, and enables address line 20.  It
; describes the kernel's segments in the global descriptor table, and
; moves the interrupt controllers' vectors clear of the processor's
; exceptions.  Then it enters protected mode and calls main.  When main returns, this code starts the first
; process.  Everything before the mode switch uses near jumps and calls
; only, because the far addresses in the kernel are protected-mode
; selectors, which mean nothing yet.
;
; The stack is the kernel stack of the first slot (uslot, param.c),
; which becomes the swapper's.  uptr, the running process's user
; structure, is set to match.

%include "mch_defs.inc"

        extern  _main, trapret, _idt
        extern  _uslot:wrt DGROUP, _uptr:wrt DGROUP
        global  _bootinfo, _basemem, _extmem, _crtcport, _crtmode, _adapter
        global  _biosmouse, _mcabus
        global  _cpu386, _cputype
        global  _hdparm, _biosgeom
        global  _gdt, _ktss
        global  pmode           ; where a process's kernel stack begins.
                                ; adb's $c names it.  The cross build's
                                ; kernel keeps only global names

        BSS
_bootinfo:
        resb    BI_SIZE
_basemem:
        resw    1               ; K of memory below 640K
_extmem:
        resw    1               ; K of memory from 1M to 16M
_crtcport:
        resw    1               ; the display's CRT controller: 3B4h for
                                ;   monochrome, 3D4h for colour
_crtmode:
        resw    1               ; what the BIOS last wrote to the display
                                ;   adapter's mode register
_adapter:
        resw    1               ; the display adapter: 2 a VGA, 1 an EGA,
                                ;   0 an MDA, a Hercules card or a CGA
_biosmouse:
        resw    1               ; 1 if the BIOS found a PS/2 mouse
_mcabus:
        resw    1               ; 1 if the bus is Micro Channel, not AT
_cpu386:
        resw    1               ; 1 if the processor is a 386 or later
_cputype:
        resw    1               ; the processor: 286, 386, 486, 586 or 686
_hdparm:
        resb    32              ; the BIOS's tables for the AT disk
                                ;   controller's two drives (wd.c)
_biosgeom:
        resw    8               ; the BIOS's first four hard disks: each
                                ;   one's heads and sectors per track
_gdt:   resb    NGDT * 8
_ktss:  resb    TS_SIZE
        alignb  2
gdtptr: resb    6               ; limit and physical address, for LGDT
idtptr: resb    6
mvgdt:  resb    48              ; descriptors for the BIOS's block move
rdspt:  resw    1               ; the boot drive: sectors per track,
rdheads:
        resw    1               ;   and heads

        TEXT
..start:
        cld
        mov     ax, ds
        push    es
        pop     ds              ; ds:si = the boot program's table
        mov     es, ax
        mov     di, _bootinfo
        mov     cx, BI_SIZE / 2
        rep movsw
        mov     ds, ax

; Is the processor a 386 or a later one?  In real mode a 286 keeps bits
; 12 to 14 of the flags clear whatever is popped into them, and a 386
; keeps what is popped.  They are cleared again at once: bit 14 is the
; nested task flag, which an IRET in protected mode acts on.  A 386 has
; two segment registers more, which mch_trap.s must see to.
        pushf
        pop     ax
        or      ah, 0x70
        push    ax
        popf
        pushf
        pop     ax
        xor     bx, bx
        test    ah, 0x70
        jz      .is286
        inc     bx
.is286: mov     [_cpu386], bx
        and     ah, 0x8F
        push    ax
        popf

; Which processor is it (hw.model, sys/kern_sysctl.c)?  A 386 keeps bit
; 18 of its 32-bit flags clear whatever is popped into them, and a 486
; keeps what is popped.  A processor keeps what is popped into bit 21 only
; if it has the CPUID instruction, which gives the processor's family.
; These are Intel's own tests (AP-485), and Linux's
; (arch/i386/kernel/head.S).  The instructions that a 286's assembler does
; not have are made with the byte 66h, which makes the instruction after
; it a 32-bit one, or given as bytes.
        mov     cx, 286
        or      bx, bx
        jz      .cpu
        mov     cx, 386
        db      0x66
        pushf                   ; pushfd
        pop     ax
        pop     dx              ; dx = bits 16 to 31
        push    dx
        push    ax              ; the flags as they are, for the last popfd
        xor     dl, 0x24        ; change bits 18 and 21
        push    dx
        push    ax
        db      0x66
        popf                    ; popfd
        db      0x66
        pushf                   ; pushfd
        pop     ax
        pop     ax
        db      0x66
        popf                    ; popfd
        xor     al, dl          ; a bit that did not change is now 1
        test    al, 0x04
        jnz     .cpu
        mov     cx, 486
        test    al, 0x20
        jnz     .cpu
        db      0x66
        xor     ax, ax          ; xor eax, eax
        inc     ax
        db      0x0F, 0xA2      ; cpuid
        mov     al, ah
        and     al, 0x0F        ; the family: 4, 5, 6 or, on later ones, 15
        cmp     al, 6
        jbe     .family
        mov     al, 6
.family:
        mov     ah, 100
        mul     ah
        add     ax, 86
        mov     cx, ax
.cpu:   mov     [_cputype], cx

        int     0x12            ; the BIOS is not there to ask later
        mov     [_basemem], ax
        mov     ah, 0x88
        int     0x15
        jnc     .ext
        xor     ax, ax
.ext:   cmp     ax, 15 * 1024   ; a 286 reaches 16M
        jbe     .ext2
        mov     ax, 15 * 1024
.ext2:  mov     [_extmem], ax

; Is the bus Micro Channel, as in a PS/2 Model 50?  INT 15h AH=C0h gives
; the address of the BIOS's table that describes the machine.  Bit 1 of
; the byte at offset 5 is set for Micro Channel.  A BIOS that does not
; know the call sets the carry flag, or returns something other than 0 in
; AH.  Linux (setup.S) and NetBSD (mca_machdep.c) ask the same way.
        mov     word [_mcabus], 0
        push    es
        mov     ah, 0xC0
        stc
        int     0x15
        jc      .atbus
        or      ah, ah
        jnz     .atbus
        test    byte [es:bx+5], 2
        jz      .atbus
        inc     word [_mcabus]
.atbus: pop     es

; The BIOS's table for each drive on the AT disk controller: 16 bytes, at
; the address in INT 41h's vector for drive 0 and in INT 46h's for drive
; 1.  wd.c takes a drive's geometry from the drive's table when the drive
; cannot report its own, as an ST-506 drive cannot.  Linux 1.x and 2.0
; copy the same tables (setup.S, hd.c).  A table may be in memory that the
; kernel uses later, so it is copied now.  ES is the kernel's data
; segment.
        push    ds
        mov     di, _hdparm
        xor     ax, ax
        mov     ds, ax
        lds     si, [0x104]     ; INT 41h
        mov     cx, 16
        rep movsb
        mov     ds, ax
        lds     si, [0x118]     ; INT 46h
        mov     cx, 16
        rep movsb
        pop     ds

; The geometry the BIOS has for each of its first four hard disks, which
; INT 13h AH=08h returns: the last head in DH, the sectors per track in
; the low six bits of CL, and from the first disk the number of disks in
; DL.  A partition table counts in this geometry, and for an IDE disk it
; can differ from what the drive itself reports.  fdisk reads it from
; the device for the whole drive (pcdisk.c).  A disk the BIOS does not
; have keeps 0.  Some BIOSes change ES and DI in this call.
        mov     si, _biosgeom
        mov     bx, 0x0180      ; BL the disk, BH how many there are
.geom:  mov     word [si], 0
        mov     word [si+2], 0
        mov     dl, bl
        sub     dl, 0x80
        cmp     dl, bh
        jae     .nogeom
        mov     dl, bl
        mov     ah, 8
        push    es
        push    si
        push    bx
        int     0x13
        pop     bx
        pop     si
        pop     es
        jc      .nogeom
        cmp     bl, 0x80
        jne     .geom2
        mov     bh, dl
.geom2: and     cx, 0x3F
        mov     [si+2], cx
        mov     cl, dh
        inc     cx
        mov     [si], cx
.nogeom:
        add     si, 4
        inc     bl
        cmp     bl, 0x84
        jb      .geom

; The display.  Every BIOS keeps the CRT controller's port in its data
; area, at 40:63h, and at 40:65h what it last wrote to the mode register
; of an MDA, a Hercules card or a CGA, which cannot be read.  Only a
; VGA's BIOS answers INT 10h AX=1A00h.  BL is then the display in use: 7
; is a VGA with a monochrome monitor, 8 one with a colour monitor, and 1
; and 2 are an MDA and a CGA that the machine has beside its VGA.  Only
; an EGA's or a VGA's BIOS answers INT 10h AH=12h BL=10h: any other
; leaves BL as it was.  Linux asks the same two questions
; (arch/i386/boot/video.S).  The console reads registers back only on a
; VGA, because an EGA's cannot be read, and turns each kind of adapter's
; picture off in its own way (cons.c).  pusha keeps the registers that
; some video BIOSes change.
        pusha
        push    es
        mov     ax, 0x40
        mov     es, ax
        mov     ax, [es:0x63]
        mov     bl, [es:0x65]
        pop     es
        mov     [_crtcport], ax
        xor     bh, bh
        mov     [_crtmode], bx
        mov     word [_adapter], 0
        mov     ax, 0x1A00
        int     0x10
        cmp     al, 0x1A
        jne     .ega
        cmp     bl, 7
        je      .vga
        cmp     bl, 8
        je      .vga
        cmp     bl, 1
        je      .old
        cmp     bl, 2
        je      .old
.ega:   mov     ah, 0x12
        mov     bl, 0x10
        int     0x10
        cmp     bl, 0x10
        je      .old
        mov     word [_adapter], 1
        jmp     short .old
.vga:   mov     word [_adapter], 2
.old:
; Whether the BIOS found a mouse on the PS/2 mouse port: bit 2 of the
; equipment word (INT 11h), which only a PS/2's BIOS, or one with a
; mouse port, sets.  Linux 1.x and 2.0 ask the BIOS the same way
; (setup.S, psaux.c).  psm.c probes only when this says so.
        mov     word [_biosmouse], 0
        int     0x11
        test    al, 4
        jz      .nomouse
        mov     word [_biosmouse], 1
.nomouse:
        popa
        call    rdload
        mov     dx, 0x3F2       ; stop the diskette drive's motor now:
        mov     al, 0x0C        ;   the BIOS will not be there to do it
        out     dx, al

        cli
        mov     ax, ds
        mov     ss, ax
        mov     sp, _uslot + UBYTES

; Address line 20.  While it is held low, as the BIOS leaves it, memory
; above 1M cannot be reached.  The ways to switch it on are tried in the
; order Linux tries them (arch/x86/boot/a20.c): the BIOS, which a later
; BIOS knows how to do; the keyboard controller's output port, which
; every AT has; and bit 1 of port 92h, which a PS/2 and many later
; chipsets have.  A keyboard controller can switch the line some time
; after it has taken the command, so after each of the last two the
; line is tested until it is on, for a few seconds at most.  If it
; never comes on, the kernel stops, unless there is no memory above 1M
; to reach.
        mov     cx, 32
        call    a20
        jne     .a20on
        pusha
        push    ds
        push    es
        mov     ax, 0x2401      ; the BIOS: switch address line 20 on
        int     0x15
        cli                     ; (the BIOS may have let interrupts in)
        pop     es
        pop     ds
        popa
        mov     cx, 32
        call    a20
        jne     .a20on
        call    kbwait
        jne     .port92         ; no keyboard controller
        mov     al, 0xD1        ; write output port
        out     0x64, al
        call    kbwait
        mov     al, 0xDF        ; address line 20 on
        out     0x60, al
        call    kbwait
        mov     al, 0xFF        ; a command that does nothing, which some
        out     0x64, al        ;   controllers want after D1h (Linux)
        call    kbwait
        call    a20wait
        jne     .a20on
.port92:
        in      al, 0x92
        or      al, 2
        and     al, 0xFE        ; bit 0 would reset the processor
        out     0x92, al
        call    a20wait
        jne     .a20on
        cmp     word [_extmem], 0
        je      .a20on
        mov     si, noa20
.say:   mov     al, [cs:si]
        inc     si
        or      al, al
        jz      .stop
        mov     ah, 0x0E
        xor     bx, bx
        int     0x10
        jmp     .say
.stop:  hlt
        jmp     .stop
.a20on:

; A descriptor for each segment the boot program loaded.
        mov     si, _bootinfo + BI_SEG
        mov     di, _gdt + GDT_KERNEL * 8
        mov     cx, [_bootinfo + BI_NSEG]
.seg:   mov     ax, [si]        ; load address, as a real-mode segment
        mov     dx, ax
        shl     ax, 4
        shr     dx, 12          ; dx:ax = its physical address
        mov     bx, [si+4]
        mov     [di], bx        ; limit
        mov     [di+2], ax
        mov     [di+4], dl
        mov     al, SD_DATA
        cmp     word [si+6], 1
        jne     .type
        mov     al, SD_CODE
.type:  mov     [di+5], al
        add     si, 8
        add     di, 8
        loop    .seg

; The physical addresses of the GDT and IDT, and the task state segment.
        mov     ax, ds
        mov     cx, ax
        shl     ax, 4
        shr     cx, 12
        mov     bx, ax          ; cx:bx = physical address of the data segment
        mov     dx, cx
        add     ax, _gdt
        adc     dx, 0
        mov     word [gdtptr], NGDT * 8 - 1
        mov     [gdtptr+2], ax
        mov     [gdtptr+4], dx
        mov     ax, cs          ; the table is in this code segment
        mov     dx, ax          ;   (mch_trap.s)
        shl     ax, 4
        shr     dx, 12
        add     ax, _idt
        adc     dx, 0
        mov     word [idtptr], NIDT * 8 - 1
        mov     [idtptr+2], ax
        mov     [idtptr+4], dx
        add     bx, _ktss
        adc     cx, 0
        mov     di, _gdt + GDT_TSS * 8
        mov     word [di], TS_SIZE - 1
        mov     [di+2], bx
        mov     [di+4], cl
        mov     byte [di+5], SD_TSS

; The BIOS puts the first interrupt controller at vectors 8 to 15, which
; are exceptions on a 286.  Reinitialize both controllers at vectors 32
; and 40, with every request masked.  On an AT bus the requests are edge
; triggered.  On Micro Channel they are level triggered, and Linux's
; time.c says that a PS/2 keeps them so whatever is written here.
%macro  PIC 2
        mov     al, %2
        out     %1, al
        jmp     short $+2       ; give the controller time
%endmacro
        mov     ah, 0x11        ; edge triggered, cascaded, ICW4 follows
        cmp     word [_mcabus], 0
        je      .icw1
        mov     ah, 0x19        ; level triggered
.icw1:  PIC     0x20, ah
        PIC     0x21, T_IRQ0    ; vectors
        PIC     0x21, 0x04      ; the second controller is on request 2
        PIC     0x21, 0x01      ; 8086 mode
        PIC     0x21, 0xFF      ; mask
        PIC     0xA0, ah
        PIC     0xA1, T_IRQ0 + 8
        PIC     0xA1, 0x02
        PIC     0xA1, 0x01
        PIC     0xA1, 0xFF

        lgdt    [gdtptr]
        lidt    [idtptr]
        smsw    ax
        or      al, 3           ; protected mode, and WAIT obeys TS (MP)
        lmsw    ax
        jmp     far pmode       ; empties the prefetch queue and loads CS

pmode:  mov     ax, DGROUP
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     sp, _uslot + UBYTES - TF_SIZE   ; below a process's frame
        mov     [_ktss + TS_SS0], ax
        mov     word [_ktss + TS_SP0], _uslot + UBYTES
        mov     word [_uptr], _uslot
        xor     ax, ax
        lldt    ax
        mov     ax, GDT_TSS << 3
        ltr     ax
        xor     bp, bp          ; the first frame: a trace ends at main
        call    far _main

; main returns when there is a first process to run.  main has filled in
; the frame at the top of the kernel stack, as if that process had been
; interrupted.  Resume the process.  The stack pointer is at that frame
; again.
        cli
        jmp     trapret

noa20:  db      "unix: cannot enable address line 20", 13, 10, 0

; Icode is what the first process runs.  It executes /etc/init, and
; exits if it cannot.  icodestart() (machdep.c) copies icode to offset 0
; of a code segment of that process.  So everything in icode is
; addressed relative to _icode, and the argument list holds near
; pointers into that segment.  To the kernel, icode is data.
        global  _icode, _szicode, _initflags
        DATA
_icode: mov     ax, 59          ; execve(init, argv, 0)
        mov     bx, init - _icode
        mov     cx, cs
        mov     dx, argv - _icode
        mov     si, cs
        xor     di, di
        xor     bp, bp
        int     0x30
        mov     ax, 1           ; exit
        int     0x30
.hang:  jmp     .hang
init:   db      "/etc/init", 0
_initflags:
        db      "-00000", 0     ; decimal ASCII initflags
        align   2
argv:   dw      init + 5 - _icode
        dw      _initflags - _icode
        dw      0
icodeend:
_szicode:
        dw      icodeend - _icode

        TEXT

; Load the RAM disk image, if the boot program's table names one.  Read
; the image from the boot drive a track at a time, through a buffer at
; RDBUF.  The BIOS moves each piece above 1M, which nothing else can do
; from real mode.  If anything fails there is no RAM disk.
RDBUF   equ     0x8000          ; the buffer, as a real-mode segment

rdload: cmp     word [_bootinfo + BI_RDSIZE], 0
        je      .done
        cmp     word [_bootinfo + BI_RDSECT], 0 ; already loaded above 1M
        je      .done
        cmp     word [_extmem], 0
        je      .fail
        mov     dl, [_bootinfo + BI_DRIVE]
        mov     ah, 8           ; the drive's geometry
        push    es
        int     0x13
        pop     es
        jc      .fail
        and     cx, 0x3F
        mov     [rdspt], cx
        mov     cl, dh
        xor     ch, ch
        inc     cx
        mov     [rdheads], cx
        mov     si, [_bootinfo + BI_RDSECT]     ; the next sector to read
        xor     di, di                          ; sectors done
.next:  mov     bp, [_bootinfo + BI_RDSIZE]
        sub     bp, di          ; sectors to go
        jz      .done
        mov     ax, si
        xor     dx, dx
        div     word [rdspt]    ; dx = sector within its track, from 0
        mov     cx, dx
        mov     bx, [rdspt]
        sub     bx, dx          ; the rest of the track
        cmp     bx, bp
        jbe     .some
        mov     bx, bp
.some:  inc     cl
        xor     dx, dx
        div     word [rdheads]  ; ax = cylinder, dx = head
        mov     ch, al
        shl     ah, 6
        or      cl, ah
        mov     dh, dl
        mov     dl, [_bootinfo + BI_DRIVE]
        mov     bp, 3           ; tries
.read:  push    bx
        push    es
        mov     al, bl
        mov     ah, 2
        mov     bx, RDBUF
        mov     es, bx
        xor     bx, bx
        int     0x13
        pop     es
        pop     bx
        jnc     .move
        xor     ax, ax
        int     0x13
        dec     bp
        jnz     .read
        jmp     short .fail
.move:  mov     word [mvgdt+16], 0xFFFF         ; from the buffer
        mov     word [mvgdt+18], (RDBUF << 4) & 0xFFFF
        mov     byte [mvgdt+20], RDBUF >> 12
        mov     byte [mvgdt+21], SD_DATA
        mov     word [mvgdt+24], 0xFFFF         ; to 1M + 512 * di
        mov     ax, di
        mov     dx, di
        shl     ax, 9
        shr     dx, 7
        add     dl, 0x10
        mov     [mvgdt+26], ax
        mov     [mvgdt+28], dl
        mov     byte [mvgdt+29], SD_DATA
        mov     cx, bx
        shl     cx, 8           ; words
        push    si
        mov     si, mvgdt
        mov     ah, 0x87
        int     0x15
        pop     si
        jc      .fail
        add     si, bx
        add     di, bx
        jmp     .next
.fail:  mov     word [_bootinfo + BI_RDSIZE], 0
.done:  ret

; Is address line 20 on?  Tests it up to CX times (0 is 65536), and
; returns "not equal" as soon as it is on, "equal" if it never was.  With
; the line held low, FFFF:7E0E is the same memory as 0000:7DFE, the end
; of the boot sector.  A new count is written at 0000:7DFE each time, and
; FFFF:7E0E is read: while the line is low, it reads back the count.
; Nothing is written above 1M, where rdload has put any RAM disk.  The
; old word at 0000:7DFE is put back.  This is Linux's test
; (arch/x86/boot/a20.c).  The write to port 80h, which nothing uses,
; makes each test take an I/O cycle, about a microsecond on any AT.
a20:    push    ds
        push    es
        push    bx
        xor     ax, ax
        mov     ds, ax
        dec     ax
        mov     es, ax
        mov     bx, [0x7DFE]
        mov     ax, bx
.test:  inc     ax
        mov     [0x7DFE], ax
        out     0x80, al
        cmp     ax, [es:0x7E0E]
        loope   .test
        mov     [0x7DFE], bx    ; (the flags stay as they are)
        pop     bx
        pop     es
        pop     ds
        ret

; The same, for up to 16 x 65536 tests: a few seconds on a slow AT.
a20wait:
        push    dx
        mov     dx, 16
.more:  xor     cx, cx
        call    a20
        jne     .out
        dec     dx
        jnz     .more           ; "equal" when it falls through
.out:   pop     dx
        ret

; Empty the keyboard controller: wait until it has taken the last byte
; sent, and throw away any byte it has for the processor, as Linux does.
; Returns "equal" when it is empty, "not equal" if it never empties, as
; when there is no controller and the status reads FFh.
kbwait: xor     cx, cx
.wait:  out     0x80, al        ; an I/O cycle's delay
        in      al, 0x64
        test    al, 1
        jz      .empty
        in      al, 0x60        ; a byte for the processor
        jmp     short .next
.empty: test    al, 2
        jz      .out            ; taken
.next:  loop    .wait
.out:   ret
