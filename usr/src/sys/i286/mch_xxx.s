; Small routines for C.  Arguments are reached through BX without a
; frame, using SS, which is always the kernel's data segment.  The
; network, whose DS is its own, calls some of these too
; (docs/network.md).

%include "mch_defs.inc"

        TEXT

; inb(port): read a byte from an I/O port.
ENTRY inb
        mov     bx, sp
        mov     dx, [ss:bx+4]
        in      al, dx
        xor     ah, ah
        retf

; outb(port, value): write a byte to an I/O port.
ENTRY outb
        mov     bx, sp
        mov     dx, [ss:bx+4]
        mov     al, [ss:bx+6]
        out     dx, al
        retf

; inw(port), outw(port, value): the same for 16 bits.
ENTRY inw
        mov     bx, sp
        mov     dx, [ss:bx+4]
        in      ax, dx
        retf

ENTRY outw
        mov     bx, sp
        mov     dx, [ss:bx+4]
        mov     ax, [ss:bx+6]
        out     dx, ax
        retf

; insb(port, buf, count), insw(port, buf, count): read count bytes, or
; words, from an I/O port into buf.  outsb and outsw write count bytes,
; or words, from buf to the port.
;       int port; char __far *buf; u_int count;
; For the network interfaces.  Their buffers are the network's mbufs, or
; its local variables on the stack, so buf is far.
ENTRY insb
        push    bp
        mov     bp, sp
        push    di
        mov     dx, [bp+6]
        les     di, [bp+8]
        mov     cx, [bp+12]
        cld
        rep insb
        pop     di
        pop     bp
        retf

ENTRY insw
        push    bp
        mov     bp, sp
        push    di
        mov     dx, [bp+6]
        les     di, [bp+8]
        mov     cx, [bp+12]
        cld
        rep insw
        pop     di
        pop     bp
        retf

ENTRY outsb
        push    bp
        mov     bp, sp
        push    si
        push    ds
        mov     dx, [bp+6]
        lds     si, [bp+8]
        mov     cx, [bp+12]
        cld
        rep outsb
        pop     ds
        pop     si
        pop     bp
        retf

ENTRY outsw
        push    bp
        mov     bp, sp
        push    si
        push    ds
        mov     dx, [bp+6]
        lds     si, [bp+8]
        mov     cx, [bp+12]
        cld
        rep outsw
        pop     ds
        pop     si
        pop     bp
        retf

; enable(), disable(): turn interrupts on or off.
ENTRY enable
        sti
        retf

ENTRY disable
        cli
        retf

; lldt(selector): make a segment the local descriptor table.
ENTRY lldt
        mov     bx, sp
        lldt    [bx+4]
        retf

; strlen(s)
;       char *s;
ENTRY strlen
        push    bp
        mov     bp, sp
        push    di
        push    ds
        pop     es
        mov     di, [bp+6]
        mov     cx, -1
        xor     al, al
        cld
        repne scasb
        mov     ax, -2
        sub     ax, cx
        pop     di
        pop     bp
        retf

; lgdtldt(): reload the LDT register after the LDT's descriptor in the
; GDT has changed.
ENTRY lgdtldt
        mov     ax, GDT_LDT << 3
        lldt    ax
        retf

; The 287.  fpsave(area) stores the 287's state in 94 bytes and leaves
; the 287 initialized.  fprestore(area) loads a saved state.  fpinit()
; starts a fresh state.  fpclex() clears the 287's exception flags, and
; with them its error output, and leaves TS as it found it, since fpclex
; is called from an interrupt.  fpts() makes the next 287 instruction trap
; (exception 7).  This is how the kernel finds out that the running
; process uses the 287.  fpclts() undoes that.
ENTRY fpsave
        mov     bx, sp
        mov     bx, [bx+4]
        fnsave  [bx]
        fwait
        retf

ENTRY fprestore
        mov     bx, sp
        mov     bx, [bx+4]
        frstor  [bx]
        retf

ENTRY fpinit
        fninit
        retf

ENTRY fpclex
        smsw    ax
        clts
        fnclex
        lmsw    ax
        retf

ENTRY fpts
        smsw    ax
        or      al, 8
        lmsw    ax
        retf

ENTRY fpclts
        clts
        retf

; The probe for a 287 (npxattach).  fpcw(&w) and fpstw(&w) start a fresh
; state and store the fresh state's control word or status word in w.
; Neither waits on the 287, which may not be there; each waits a moment
; instead for a 287 that is there to finish the store.  fpsetpm() tells a
; 287 that was found that the processor is in protected mode.  fpemulate()
; is for a machine without a 287: it sets EM and TS, so that every 287
; instruction traps, and every WAIT too, MP being set already.
ENTRY fpcw
        mov     bx, sp
        mov     bx, [bx+4]
        fninit
        fnstcw  [bx]
        pusha
        popa
        retf

ENTRY fpstw
        mov     bx, sp
        mov     bx, [bx+4]
        fnstsw  [bx]
        pusha
        popa
        retf

ENTRY fpsetpm
        fsetpm
        retf

ENTRY fpemulate
        smsw    ax
        or      al, 0x0E
        lmsw    ax
        retf

; intsoff(): turn interrupts off, and return the flags as they were.
; intson(flags): restore those flags.
ENTRY intsoff
        pushf
        pop     ax
        cli
        retf

ENTRY intson
        mov     bx, sp
        push    word [bx+4]
        popf
        retf

; lar(selector): return the access byte of the segment a selector names,
; or -1 if the selector names nothing a process could reach.
ENTRY lar
        mov     bx, sp
        mov     bx, [bx+4]
        or      bl, 3
        lar     ax, bx
        jz      .ok
        mov     ax, -1
        retf
.ok:    mov     al, ah
        xor     ah, ah
        retf

; insque(element, after), remque(element): doubly linked queues whose
; elements begin with the forward and backward links.
ENTRY insque
ENTRY _insque
        mov     bx, sp
        push    si
        push    di
        mov     si, [ss:bx+4]   ; element
        mov     di, [ss:bx+6]   ; the one it follows
        mov     bx, [di]        ; the one it precedes
        mov     [si], bx
        mov     [si+2], di
        mov     [di], si
        mov     [bx+2], si
        pop     di
        pop     si
        retf

ENTRY remque
ENTRY _remque
        mov     bx, sp
        push    si
        mov     si, [ss:bx+4]
        mov     bx, [si]        ; next
        mov     si, [si+2]      ; previous
        mov     [si], bx
        mov     [bx+2], si
        pop     si
        retf

; The two loops below scan text a byte at a time: a terminal's output,
; and file names.  The compiler's code for the same loops takes three
; times as long.  Each has its C version beside it.

; scanc(size, cp, table, mask): of the size bytes at cp, return how many
; are left from the first byte whose entry in table has a bit of mask.
;       u_int size; u_char *cp, table[]; int mask;
; ttwrite uses it to find how many characters can go to the output queue
; unchanged.  In C:
;       end = &cp[size];
;       while (cp < end && (table[*cp] & mask) == 0)
;               cp++;
;       return (end - cp);
ENTRY scanc
        push    bp
        mov     bp, sp
        push    si
        mov     cx, [bp+6]
        mov     si, [bp+8]
        mov     bx, [bp+10]
        mov     ah, [bp+12]
        jcxz    .done
        cld
.next:  lodsb
        xlatb
        test    al, ah
        loopz   .next
        jz      .done           ; no byte matched
        inc     cx              ; the matching byte counts as left
.done:  mov     ax, cx
        pop     si
        pop     bp
        retf

; namecomp(cp, name, strict, hp): copy to name the pathname component
; that starts at cp and ends before a slash or the null.  Add a null
; after it.
;       u_char *cp; char *name; int strict; unsigned *hp;
; Returns the component's length, and stores its hash through hp.  On an
; error it returns the negative of the error namei gives.  The C version,
; and the definition of the hash, are in sys/ufs_namei.c, which calls
; namecomp.
ENTRY namecomp
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     si, [bp+6]
        mov     di, [bp+8]
        push    ds
        pop     es
        xor     ax, ax
        xor     bx, bx          ; the sum of the characters
        xor     dx, dx          ; running sum of those sums
        mov     cx, MAXNAMLEN + 1
        cld
.next:  lodsb
        cmp     al, '/'
        je      .end
        test    al, al
        jz      .end
        js      .high
.keep:  stosb
        add     bx, ax
        add     dx, bx
        loop    .next
        mov     ax, -ENAMETOOLONG       ; a character beyond MAXNAMLEN
        jmp     short .out
.high:  cmp     al, '/' | 0x80
        je      .inval
        cmp     word [bp+10], 0
        je      .keep
.inval: mov     ax, -EINVAL
        jmp     short .out
.end:   mov     byte [di], 0
        sub     di, [bp+8]      ; the length, n
        mov     cx, dx
        lea     ax, [di+1]
        mul     bx
        sub     ax, cx          ; (n + 1) * sum - sum of sums
        mov     bx, [bp+12]
        mov     [bx], ax
        mov     ax, di
.out:   pop     di
        pop     si
        pop     bp
        retf

; cpustop(): halt the processor, with interrupts off so it stays halted.
ENTRY cpustop
        cli
        hlt
        retf
