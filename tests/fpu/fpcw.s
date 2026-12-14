; For fpcheck.c: the 287's control and status words, and two of its
; instructions that compiled code does not use as fpcheck needs them.
        bits    16
        cpu     286
        segment _TEXT public align=2 class=CODE

; setcw(cw): load the control word
        global  _setcw
_setcw: push    bp
        mov     bp, sp
        fldcw   [bp+4]
        pop     bp
        ret

; getsw(): the status word.  clrex(): clear the status word's exception
; flags.
        global  _getsw, _clrex
_getsw: fstsw   ax
        ret
_clrex: fclex
        ret

; rndint(x): the double x rounded to an integer by the control word
        global  _rndint
_rndint: push   bp
        mov     bp, sp
        fld     qword [bp+4]
        frndint
        pop     bp
        ret

; fistl(x): the double x rounded to a long by the control word
        global  _fistl
_fistl: push    bp
        mov     bp, sp
        sub     sp, 4
        fld     qword [bp+4]
        fistp   dword [bp-4]
        fwait
        mov     ax, [bp-4]
        mov     dx, [bp-2]
        mov     sp, bp
        pop     bp
        ret
