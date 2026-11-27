; mcount (NASM), which counts a function's calls for prof(1).  The 286's
; version of the PDP-11's (../../pdp/csu/mcount.s).  Small model only,
; where IP alone gives the place in the program (profil(2)).
;
; A function compiled with cc -p calls mcount once it has set up its
; stack frame (lib/ccom/i286/c15.c).  The system call stubs of the
; profiling C library, libc_p.a, call it at their start
; (../sys/mkstubs.c).  The argument is the address of the function's
; counter, two words of data:
;
;	L5:	dw	0, _foo
;
; The first word is the address of the function's call count, a long.
; It is 0 until the first call.  The first call takes the next struct
; cnt that monitor() has made room for (mon.c), and stores the second
; word, the function's address, there.  Each call adds one to the
; count.  Nothing is counted until monitor() has made room.  When the
; room runs out, mcount says so once, and a function that has no count
; yet does not get one.  mcount changes AX, BX and CX.  The one time it
; reports, it calls write() and may change whatever any call may.

%include "DEFS.inc"

        segment _DATA public align=2 class=DATA
        segment _BSS public align=2 class=BSS
        group   DGROUP _DATA _BSS

        extern  __countbase, __countend, _write
        global  mcount

        segment _TEXT
mcount:
        mov     bx, sp
        mov     bx, [bx+2]      ; the counter
        mov     ax, [bx]        ; where its count is
        or      ax, ax
        jz      .first
.count: mov     bx, ax
        add     word [bx], 1
        adc     word [bx+2], 0
        ret
.first: mov     ax, [__countbase] ; the next struct cnt
        or      ax, ax
        jz      .none           ; no room yet, or none left
        cmp     ax, [__countend]
        jae     .full
        mov     cx, [bx+2]      ; the function's address
        xchg    ax, bx
        mov     [bx], cx        ; is its pc
        lea     cx, [bx+2]      ; and this its ncall
        add     bx, 6
        mov     [__countbase], bx
        mov     bx, ax
        mov     [bx], cx
        mov     ax, cx
        jmp     .count
.full:  mov     word [__countbase], 0
        mov     ax, .end - .msg
        push    ax
        mov     ax, .msg
        push    ax
        mov     ax, 2
        push    ax
        call    _write          ; write(2, msg, sizeof msg)
        add     sp, 6
.none:  ret

        segment _DATA
.msg:   db      "mcount: counter overflow", 10
.end:
