; Copies: between the kernel and a process, between far addresses in the
; kernel, and between pieces of memory given by physical address.
;
; An address in a process is a selector and an offset (uaddr_t, seg.h).
; The routines that take one load the selector with its privilege bits
; set to ring 3.  So the processor itself refuses a segment the process
; could not have used.  The processor's limit and write-protection
; checks catch a bad offset or length.  Either way the result is a fault
; in the kernel, which trap() turns into a jump to the address in
; nofault.
;
; The kernel's side of each copy is a far pointer too.  So the same
; routines serve the kernel's data segment, a buffer, and anything else
; the kernel can address.  A near pointer is converted to far where the
; function is declared (seg.h).
;
; nofault is reached through SS, which is always the kernel's data
; segment.  So the network, whose DS is its own, can call these routines
; too (docs/network.md).

%include "mch_defs.inc"

        global  _nofault
        extern  _gdt:wrt DGROUP
; Nothing links to these.  They are in the symbol table so that a
; profile (tools/kprof.py) charges the code after each label to that
; label, not to the function before it.
        global  copy, str, window

        BSS
_nofault:
        resw    1               ; where trap() sends a fault in the kernel

        TEXT

; incopy(cs, ip): is cs:ip in the routines below that set nofault, from
; here to copyhi?  trap() sends a fault to nofault only if cs:ip is in
; those routines.  A fault anywhere else is not those routines', even if
; one of them had set nofault when an interrupt came.
ENTRY incopy
        mov     bx, sp
        xor     ax, ax
        mov     cx, cs
        cmp     cx, [ss:bx+4]
        jne     .no
        mov     cx, [ss:bx+6]
        cmp     cx, copylo
        jb      .no
        cmp     cx, copyhi
        jae     .no
        inc     ax
.no:    retf

copylo:
; copyin(from, to, count): copy from a process to the kernel.
;       uaddr_t from; void __far *to; u_int count;
; Returns 0, or EFAULT.
ENTRY copyin
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        mov     word [ss:_nofault], cpfault
        les     di, [bp+10]
        mov     cx, [bp+14]
        mov     si, [bp+6]
        mov     ax, [bp+8]
        or      al, 3
        mov     ds, ax
        jmp     short copy

; copyout(from, to, count): copy from the kernel to a process.
;       void __far *from; uaddr_t to; u_int count;
; Returns 0, or EFAULT.
ENTRY copyout
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        mov     word [ss:_nofault], cpfault
        mov     di, [bp+10]
        mov     cx, [bp+14]
        mov     ax, [bp+12]
        or      al, 3
        mov     es, ax
        lds     si, [bp+6]

copy:   cld
        shr     cx, 1
        rep movsw
        jnc     .even
        movsb
.even:  xor     ax, ax
done:   pop     ds
        mov     word [ss:_nofault], 0
        pop     di
        pop     si
        pop     bp
        retf

cpfault:
        mov     ax, EFAULT
        jmp     done

; bcopy(from, to, count): copy memory in the kernel.
;       void __far *from, *to; u_int count;
; The addresses are far so that this serves memory outside the kernel's
; data segment as well as in it.  Two pieces of one segment may overlap.
ENTRY bcopy
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        les     di, [bp+10]
        mov     cx, [bp+14]
        lds     si, [bp+6]
        mov     ax, ds
        mov     dx, es
        cmp     ax, dx
        jne     copy
        cmp     si, di
        jae     copy
        mov     ax, si
        add     ax, cx
        cmp     ax, di
        jbe     copy
        std                     ; overlapping, and moving upward: copy
        add     si, cx          ;   from the top down
        add     di, cx
        dec     si
        dec     di
        rep movsb
        cld
        xor     ax, ax
        jmp     done

; bzero(p, count): clear memory in the kernel.
;       void __far *p; u_int count;
ENTRY bzero
        push    bp
        mov     bp, sp
        push    di
        les     di, [bp+6]
        mov     cx, [bp+10]
        xor     ax, ax
        cld
        shr     cx, 1
        rep stosw
        jnc     .even
        stosb
.even:  pop     di
        pop     bp
        retf

; bcmp(a, b, count): compare memory in the kernel.
;       void __far *a, *b; u_int count;
; Returns 0 if the two are the same.
ENTRY bcmp
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        les     di, [bp+10]
        mov     cx, [bp+14]
        lds     si, [bp+6]
        xor     ax, ax
        cld
        jcxz    .same
        repe cmpsb
        je      .same
        inc     ax
.same:  pop     ds
        pop     di
        pop     si
        pop     bp
        retf

; copyinstr(from, to, max, done): copy a string from a process.
;       uaddr_t from; char __far *to; u_int max, *done;
; copyoutstr(from, to, max, done): copy a string to a process.
;       char __far *from; uaddr_t to; u_int max, *done;
; copystr(from, to, max, done): copy a string inside the kernel.
;       char __far *from, *to; u_int max, *done;
; Each copies up to and including the null, and stores the number of
; bytes copied through done if it is not zero.  Returns 0, ENOENT if
; there was no null in max bytes, or EFAULT.
ENTRY copyinstr
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        mov     word [ss:_nofault], strfault
        les     di, [bp+10]
        mov     si, [bp+6]
        mov     ax, [bp+8]
        or      al, 3
        mov     ds, ax
        jmp     short str

ENTRY copyoutstr
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        mov     word [ss:_nofault], strfault
        mov     di, [bp+10]
        mov     ax, [bp+12]
        or      al, 3
        mov     es, ax
        lds     si, [bp+6]
        jmp     short str

ENTRY copystr
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        mov     word [ss:_nofault], strfault
        les     di, [bp+10]
        lds     si, [bp+6]

str:    mov     cx, [bp+14]
        mov     dx, cx
        cld
        jcxz    .long
.next:  lodsb
        stosb
        or      al, al
        loopnz  .next
        jnz     .long
        xor     ax, ax
        jmp     short strdone
.long:  mov     ax, ENOENT
strdone:
        pop     ds
        mov     word [ss:_nofault], 0
        sub     dx, cx
        mov     bx, [bp+16]
        or      bx, bx
        jz      .nocount
        mov     [bx], dx
.nocount:
        pop     di
        pop     si
        pop     bp
        retf

strfault:
        mov     ax, EFAULT
        jmp     strdone

; fubyte(addr), fuword(addr): fetch a byte or a word from a process.
;       uaddr_t addr;
; Return the value, or -1 if it cannot be read.  The PDP-11's separate
; calls for instruction space are the same routines here.
ENTRY fubyte
ENTRY fuibyte
        mov     bx, sp
        mov     word [ss:_nofault], fufault
        mov     ax, [ss:bx+6]
        or      al, 3
        mov     es, ax
        mov     bx, [ss:bx+4]
        mov     al, [es:bx]
        xor     ah, ah
        mov     word [ss:_nofault], 0
        retf

ENTRY fuword
ENTRY fuiword
        mov     bx, sp
        mov     word [ss:_nofault], fufault
        mov     ax, [ss:bx+6]
        or      al, 3
        mov     es, ax
        mov     bx, [ss:bx+4]
        mov     ax, [es:bx]
        mov     word [ss:_nofault], 0
        retf

; subyte(addr, value), suword(addr, value): store a byte or a word in a
; process.
; Return 0, or -1 if it cannot be written.
ENTRY subyte
ENTRY suibyte
        mov     bx, sp
        mov     word [ss:_nofault], fufault
        mov     ax, [ss:bx+6]
        or      al, 3
        mov     es, ax
        mov     al, [ss:bx+8]
        mov     bx, [ss:bx+4]
        mov     [es:bx], al
        xor     ax, ax
        mov     [ss:_nofault], ax
        retf

ENTRY suword
ENTRY suiword
        mov     bx, sp
        mov     word [ss:_nofault], fufault
        mov     ax, [ss:bx+6]
        or      al, 3
        mov     es, ax
        mov     ax, [ss:bx+8]
        mov     bx, [ss:bx+4]
        mov     [es:bx], ax
        xor     ax, ax
        mov     [ss:_nofault], ax
        retf

fufault:
        mov     word [ss:_nofault], 0
        mov     ax, -1
        retf
copyhi:

; Point a GDT descriptor at memory.  The selector is in BX, and the
; physical address is at [BP+SI].  The descriptor covers the whole 64K
; from there.
window: mov     word [_gdt+bx], 0xFFFF
        mov     ax, [bp+si]
        mov     [_gdt+bx+2], ax
        mov     ax, [bp+si+2]
        mov     ah, SD_DATA
        mov     [_gdt+bx+4], ax
        ret

; pcopy(from, to, count): copy memory, by physical address.
;       long from, to; u_int count;
; pclear(addr, count): clear memory, by physical address.
;       long addr; u_int count;
; Neither may run past 64K from where it starts.  A count of 0 does
; nothing.  They use the two descriptors reserved for them, so only the
; top half of the kernel may call them.  An interrupt handler that used
; pcopy would move the descriptors out from under the copy it
; interrupted, so a handler calls ipcopy (machdep.c) instead.
ENTRY pcopy
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        mov     bx, GDT_TMP1 << 3
        mov     si, 6
        call    window
        mov     bx, GDT_TMP2 << 3
        mov     si, 10
        call    window
        mov     cx, [bp+14]
        mov     ax, GDT_TMP2 << 3
        mov     es, ax
        mov     ax, GDT_TMP1 << 3
        mov     ds, ax
        xor     si, si
        xor     di, di
        jmp     copy

ENTRY pclear
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     bx, GDT_TMP2 << 3
        mov     si, 6
        call    window
        mov     cx, [bp+10]
        mov     ax, GDT_TMP2 << 3
        mov     es, ax
        xor     di, di
        xor     ax, ax
        cld
        shr     cx, 1
        rep stosw
        jnc     .even
        stosb
.even:  pop     di
        pop     si
        pop     bp
        retf

; pinsw(port, addr, count): read count words from an I/O port into
; memory, by physical address.  poutsw(port, addr, count): write count
; words from memory to the port.
;       int port; long addr; u_int count;
; Neither may run past 64K from where it starts.  They are for disk
; drivers, which move sectors to and from buffers and processes known
; only by physical address.  They use a descriptor of their own, so they
; may be called from an interrupt.  But every caller must be at splbio
; or above, or one call could interrupt another.
ENTRY pinsw
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     bx, GDT_BIO << 3
        mov     si, 8
        call    window
        mov     ax, GDT_BIO << 3
        mov     es, ax
        xor     di, di
        mov     dx, [bp+6]
        mov     cx, [bp+12]
        cld
        rep insw
        pop     di
        pop     si
        pop     bp
        retf

ENTRY poutsw
        push    bp
        mov     bp, sp
        push    si
        push    ds
        mov     bx, GDT_BIO << 3
        mov     si, 8
        call    window
        mov     dx, [bp+6]
        mov     cx, [bp+12]
        mov     ax, GDT_BIO << 3
        mov     ds, ax
        xor     si, si
        cld
        rep outsw
        pop     ds
        pop     si
        pop     bp
        retf

; pinsb(port, addr, count), poutsb(port, addr, count): the same for
; count bytes, for a disk controller whose data port is 8 bits wide.
ENTRY pinsb
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     bx, GDT_BIO << 3
        mov     si, 8
        call    window
        mov     ax, GDT_BIO << 3
        mov     es, ax
        xor     di, di
        mov     dx, [bp+6]
        mov     cx, [bp+12]
        cld
        rep insb
        pop     di
        pop     si
        pop     bp
        retf

ENTRY poutsb
        push    bp
        mov     bp, sp
        push    si
        push    ds
        mov     bx, GDT_BIO << 3
        mov     si, 8
        call    window
        mov     dx, [bp+6]
        mov     cx, [bp+12]
        mov     ax, GDT_BIO << 3
        mov     ds, ax
        xor     si, si
        cld
        rep outsb
        pop     ds
        pop     si
        pop     bp
        retf

; pinsw2(port, hiport, addr, count): read count words a byte at a time:
; each word's low byte from port, then its high byte from hiport.
; poutsw2(port, hiport, addr, count): write count words a byte at a
; time: each word's high byte to hiport, then its low byte to port.
;       int port, hiport; long addr; u_int count;
; These are for an XT-IDE card, which holds the high byte of the drive's
; 16 data lines in a latch (wd.c).  The order matters: reading the low
; byte loads the latch, and writing the low byte sends the drive both
; bytes.  As pinsw and poutsw, but the count must be a multiple of 8, as a
; sector is, and not 0: the loops move eight words a pass, since each pass
; costs as much as a word does.
ENTRY pinsw2
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     bx, GDT_BIO << 3
        mov     si, 10
        call    window
        mov     ax, GDT_BIO << 3
        mov     es, ax
        xor     di, di
        mov     dx, [bp+6]
        mov     bx, [bp+8]
        mov     cx, [bp+14]
        shr     cx, 3
        cld
.next:
%rep 8
        insb
        xchg    dx, bx
        insb
        xchg    dx, bx
%endrep
        loop    .next
        pop     di
        pop     si
        pop     bp
        retf

ENTRY poutsw2
        push    bp
        mov     bp, sp
        push    si
        push    ds
        mov     bx, GDT_BIO << 3
        mov     si, 10
        call    window
        mov     dx, [bp+6]
        mov     bx, [bp+8]
        mov     cx, [bp+14]
        mov     ax, GDT_BIO << 3
        mov     ds, ax
        xor     si, si
        shr     cx, 3
        cld
.next:
%rep 8
        lodsb
        xchg    dx, bx
        outsb
        xchg    dx, bx
        out     dx, al
%endrep
        loop    .next
        pop     ds
        pop     si
        pop     bp
        retf
