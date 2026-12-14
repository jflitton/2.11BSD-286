; Calls between the kernel and the network (net_mac.h, docs/network.md).
;
; The network's code is compiled with a data segment of its own,
; NET_GROUP, and runs on the kernel's stacks.  In the network's code DS is
; NET_GROUP and SS is the kernel's DGROUP, so the network's code reaches
; the kernel's data through SS.  These routines are the only way to call
; between the two:
;
;       KScall(func, nbytes, args...)   the kernel calls the network
;       SKcall(func, nbytes, args...)   the network calls the kernel
;               int (*func)(); u_int nbytes;
;
; Each pushes the nbytes of arguments again as a frame for func, sets DS
; to the callee's segment for the call, and restores the caller's DS on
; return.  func's result comes back in AX, or DX:AX.
;
; netuptr is the network's copy of uptr, through which the network sees u.
; KScall sets it from the running process's uptr.  SKcall restores it
; after a call, because other processes may have run during the call and
; called the network themselves.  Each routine restores the value it
; found, so a call that arrives in an interrupt leaves netuptr as it was.
; The network never touches u at interrupt level.

%include "mch_defs.inc"

        extern  _uptr:wrt DGROUP, _spending:wrt DGROUP
        extern  _time:wrt DGROUP, _lbolt:wrt DGROUP, _selwait:wrt DGROUP
        extern  _cfreecount:wrt DGROUP

        segment NET_DATA public align=2 class=FAR_DATA
        segment NET_BSS public align=2 class=FAR_DATA
        group   NET_GROUP NET_DATA NET_BSS

; Kernel variables that the network reads through SS.  Each of these holds
; a variable's address in the kernel's data segment, which the network's
; own code cannot name (net_mac.h).
        segment NET_DATA
        global  _ktime, _klbolt, _kselwait, _kcfreecount
_ktime:         dw      _time
_klbolt:        dw      _lbolt
_kselwait:      dw      _selwait
_kcfreecount:   dw      _cfreecount

        segment NET_BSS
        global  _netuptr
_netuptr:
        resw    1

        TEXT

ENTRY KScall
        push    bp
        mov     bp, sp
        push    si
        push    ds
        mov     ax, NET_GROUP
        mov     ds, ax
        push    word [_netuptr]
        mov     ax, [ss:_uptr]
        mov     [_netuptr], ax
        call    args
        call    far [bp+6]
        add     sp, [bp+10]
        pop     word [_netuptr]
        pop     ds
        pop     si
        pop     bp
        retf

ENTRY SKcall
        push    bp
        mov     bp, sp
        push    si
        push    ds
        push    word [_netuptr]
        call    args
        push    ss
        pop     ds
        call    far [bp+6]
        add     sp, [bp+10]
        mov     ds, [bp-4]
        pop     word [_netuptr]
        pop     ds
        pop     si
        pop     bp
        retf

; Push the arguments of the call whose frame BP points at, last argument
; first.  args pops its own return address first, so the arguments stay
; on the stack when it returns.
args:   pop     cx
        mov     si, [bp+10]
.next:  sub     si, 2
        jb      .done
        push    word [bp+12+si]
        jmp     short .next
.done:  jmp     cx

; setsoftnet(): request a software interrupt that runs netintr once the
; level drops below splnet (machdep.c).  The network may call this at any
; level.
ENTRY setsoftnet
        or      word [ss:_spending], SP_NET
        retf

; mfsd(addr): return the word at addr in the network's data.
; mtsd(addr, w): set that word.  For the kernel, which holds network
; addresses but cannot otherwise follow them.
;       int *addr; int w;
ENTRY mfsd
        mov     bx, sp
        push    ds
        mov     ax, NET_GROUP
        mov     ds, ax
        mov     bx, [ss:bx+4]
        mov     ax, [bx]
        pop     ds
        retf

ENTRY mtsd
        mov     bx, sp
        push    ds
        mov     ax, NET_GROUP
        mov     ds, ax
        mov     ax, [ss:bx+6]
        mov     bx, [ss:bx+4]
        mov     [bx], ax
        pop     ds
        retf
