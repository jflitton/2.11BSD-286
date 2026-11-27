; C start-up (NASM): the small model; with -DFAR, the medium; with -DFAR
; and -DFARDATA, the large.  This must be the first file linked.  With
; -DMCRT0 it is mcrt0.o, the small model's start-up for profiling, which
; cc -p links first, as upstream does (../../pdp/csu/crt0.s).  mcrt0.o
; calls monstartup() (mon.c), which gets room above the break for a
; profile of the program's code.  Its exit() writes the profile to
; mon.out, for prof(1).
;
; The kernel starts a program (docs/processes.md) with DS, ES and SS all
; set to its data segment, and SP pointing at the argument count.  After
; the count come the pointers to the arguments, a null, the pointers to
; the environment and a null.  BX holds the break.  The program's stack
; lies between its data and the break, so the program has no other way
; to know where its memory ends.

%include "DEFS.inc"

; The segments are declared here in the order they take in the program.
; _NULL comes first in the data segment, so that nothing a program can
; point at is at offset 0, whose address would be a null pointer.  The
; compiler's constants (CONST, CONST2) are of class DATA and go with
; _DATA.  _TEXT, which DEFS.inc declares, is the first code segment.  In
; the medium model each C file's code is a segment of its own,
; NAME_TEXT, and the library's assembly shares _TEXT.
        segment _NULL public align=2 class=BEGDATA
        segment _DATA public align=2 class=DATA
        segment _BSS public align=2 class=BSS
        group   DGROUP _NULL _DATA _BSS

        segment _NULL
        dw      0, 0            ; a null string pointer reads as ""

        extern  _main, _strrchr
        global  _environ, ___progname, __curbrk, __minbrk
%ifdef MCRT0
        extern  _monstartup, _monitor, __cleanup, __exit, _etext
        global  _exit
%else
        extern  _exit
%endif

%ifndef FARDATA
        segment _DATA
___progname:
        dw      empty           ; the last part of the program's name
empty:  db      0

        segment _BSS
_environ:
        resw    1
__curbrk:                       ; the break, as brk() and sbrk() keep it
        resw    1
__minbrk:                       ; and where it started, below which it
        resw    1               ;   would cut into the stack

        segment _TEXT
..start:
        mov     [__curbrk], bx
        mov     [__minbrk], bx
%ifdef MCRT0
        mov     ax, _etext
        push    ax
        mov     ax, eprol
        push    ax
        call    _monstartup     ; monstartup(eprol, etext)
        add     sp, 4
%endif
        mov     bx, sp
        mov     ax, [bx]        ; argc
        lea     cx, [bx+2]      ; argv
        mov     dx, ax
        inc     dx
        shl     dx, 1
        add     dx, cx          ; envp, after argv and its null
        mov     [_environ], dx
        push    dx
        push    cx
        push    ax
        or      ax, ax
        jz      .call
        mov     bx, cx
        mov     bx, [bx]        ; argv[0]
        mov     [___progname], bx
        mov     ax, '/'
        push    ax
        push    bx
        CALLC   _strrchr
        add     sp, 4
        or      ax, ax
        jz      .call
        inc     ax
        mov     [___progname], ax
.call:  CALLC   _main
        push    ax
        CALLC   _exit           ; exit(main(argc, argv, envp))
.hang:  jmp     .hang

%ifdef MCRT0
; exit() for profiling: write the profile to mon.out with monitor(0),
; then do what the C library's exit() does (../../stdio/exit.c).
_exit:
        xor     ax, ax
        push    ax
        call    _monitor
        pop     ax
        call    __cleanup
        pop     ax              ; drop the return address: the status
                                ;   is left as _exit's argument
        call    __exit
eprol:                          ; where the profile begins
%else
%ifndef FAR
; mcount and moncontrol() that do nothing, for a program that has a file
; compiled with cc -p but is not itself linked with cc -p.
        global  mcount, _moncontrol
mcount:
_moncontrol:
        ret
%endif
%endif

%else

; The large model.  Every pointer here is far, including those that the
; kernel left on the stack.  The arguments and the environment are in
; this segment, the program's own data, and their pointers carry its
; selector.  A null pointer has selector 0, through which nothing can be
; read.
        segment _DATA
___progname:
        dw      empty, DGROUP
empty:  db      0

        segment _BSS
_environ:
        resd    1
__curbrk:
        resd    1
__minbrk:
        resd    1

        segment _TEXT
..start:
        mov     [__curbrk], bx
        mov     [__curbrk+2], ds
        mov     [__minbrk], bx
        mov     [__minbrk+2], ds
        mov     bp, sp
        mov     ax, [bp]        ; argc
        lea     cx, [bp+2]      ; argv
        mov     dx, ax
        inc     dx
        shl     dx, 2
        add     dx, cx          ; envp, after argv and its null
        mov     [_environ], dx
        mov     [_environ+2], ss
        push    ss
        push    dx
        push    ss
        push    cx
        push    ax
        or      ax, ax
        jz      .call
        les     bx, [bp+2]      ; argv[0]
        mov     [___progname], bx
        mov     [___progname+2], es
        mov     ax, '/'
        push    ax
        push    es
        push    bx
        CALLC   _strrchr
        add     sp, 6
        mov     cx, ax
        or      cx, dx
        jz      .call
        inc     ax
        mov     [ss:___progname], ax
        mov     [ss:___progname+2], dx
.call:  CALLC   _main
        push    ax
        CALLC   _exit           ; exit(main(argc, argv, envp))
.hang:  jmp     .hang
%endif
