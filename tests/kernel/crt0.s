; Start of a small-model test program (NASM), and the few things its C
; cannot do for itself.  The kernel starts a program with its stack at
; the bottom of its data segment, below the data, and the stack pointer
; at main's arguments: the argument count, and the addresses of the
; lists of pointers to the arguments and to the environment.

        bits    16
        cpu     286

; This file is linked first, so the order of segments here is their order
; in the program.  _STACK comes first in the data segment.  The cross
; build links tools/stack.asm next, which reserves the stack there; the
; system's own ld puts the stack below the data without tools/stack.asm.
        segment _TEXT public align=2 class=CODE
        segment _STACK public align=2 class=BEGDATA
        segment _DATA public align=2 class=DATA
        segment _BSS public align=2 class=BSS
        group   DGROUP _STACK _DATA _BSS

        extern  _main, __exit
        global  _environ, _sigtramp, _getsp, _getcs, _getds, _startbrk

        segment _BSS
_environ:
        resw    1
brk0:   resw    1

        segment _TEXT
..start:
        mov     [brk0], bx      ; the kernel says where the break is
        mov     bx, sp
        mov     ax, [bx]        ; argc
        mov     cx, [bx+2]      ; argv
        mov     dx, [bx+4]      ; envp
        mov     [_environ], dx
        push    dx
        push    cx
        push    ax
        call    _main
        push    ax
        call    __exit
.hang:  jmp     .hang

; The kernel continues a process here to deliver a signal.  The handler's
; address is in DX:AX.  On the stack are the signal's number, a code, the
; far address of the context to resume, and that context.  Call
; handler(sig, code, scp), then resume the context.
_sigtramp:
        mov     bx, sp
        push    word [bx+4]
        push    word [bx+2]
        push    word [bx]
        call    ax
        add     sp, 6
        mov     bx, sp
        mov     cx, [bx+6]
        mov     bx, [bx+4]
        mov     ax, 103         ; sigreturn
        int     0x30
.hang:  jmp     .hang

_startbrk:
        mov     ax, [brk0]
        ret
_getsp: mov     ax, sp
        ret
_getcs: mov     ax, cs
        ret
_getds: mov     ax, ds
        ret

; rawsigaction(off, sel, sig, sa): the kernel's sigaction with any far
; address, sel:off, as the trampoline.  The C library's stub always
; passes the program's own code segment there.  sa is in the data
; segment.  Nothing is asked about the old action.
        global  _rawsigaction
_rawsigaction:
        push    bp
        mov     bp, sp
        xor     ax, ax
        push    ax
        push    ax
        push    ds
        push    word [bp+10]
        push    word [bp+8]
        push    word [bp+6]
        push    word [bp+4]
        mov     bx, sp
        mov     cx, ss
        mov     ax, 31          ; sigaction
        int     0x30
        mov     sp, bp
        pop     bp
        ret

; outb(): an instruction a process may not execute.
        global  _outb
_outb:  out     0x80, al
        ret

; loadfs(sel), loadgs(sel): load FS or GS with a selector.  peekfs(),
; peekgs(): the byte at offset 0 of the segment FS or GS names.  Only a
; 386 or a later processor has the two registers.  On a 286 each of
; these instructions is an illegal one.  Each is two bytes long, for
; init.c's skip, and is given as bytes because this file is assembled
; for a 286.
        global  _loadfs, _loadgs, _peekfs, _peekgs
_loadfs:
        mov     bx, sp
        mov     ax, [bx+2]
        db      0x8E, 0xE0      ; mov fs, ax
        ret
_loadgs:
        mov     bx, sp
        mov     ax, [bx+2]
        db      0x8E, 0xE8      ; mov gs, ax
        ret
_peekfs:
        push    si
        xor     si, si
        xor     ax, ax
        db      0x64, 0xAC      ; fs lodsb
        pop     si
        ret
_peekgs:
        push    si
        xor     si, si
        xor     ax, ax
        db      0x65, 0xAC      ; gs lodsb
        pop     si
        ret

; fpdiv(a, b, cw): a / b by the 287, with control word cw, as an
; integer.  With the zero divide exception unmasked, 1 / 0 is an error.
; On an AT-compatible machine the error is interrupt request 13, and the
; machine holds the 287 busy until the kernel has seen it, so the fistp
; waits until then.
        global  _fpdiv
_fpdiv:
        push    bp
        mov     bp, sp
        fninit
        fldcw   [bp+8]
        fild    word [bp+4]
        fild    word [bp+6]
        fdivp   st1
        fistp   word [bp+4]
        fwait
        mov     ax, [bp+4]
        pop     bp
        ret
