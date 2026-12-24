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

; Each of the 287's six arithmetic instructions in each of its four
; forms, as double NAME(a, b).  %1 is the instruction's reg field, which
; says what it works out: 0 adds, 1 multiplies, 4 and 5 subtract and 6
; and 7 divide, each one way and the other.  %2 is that field in place,
; eight times %1.  The instructions are given as bytes, because an
; assembler's names for them do not say which reg field they have.
;       am: ST is a, and b is in memory
;       ar: ST is a and ST(1) is b; the result goes to ST
;       as: ST is b and ST(1) is a; the result goes to ST(1)
;       ap: the same, and ST is popped
%macro  ARITH 2
        global  _am%1, _ar%1, _as%1, _ap%1
_am%1:  push    bp
        mov     bp, sp
        fld     qword [bp+4]
        db      0xDC, 0x46 + %2, 12     ; with qword [bp+12]
        pop     bp
        ret
_ar%1:  push    bp
        mov     bp, sp
        fld     qword [bp+12]
        fld     qword [bp+4]
        db      0xD8, 0xC1 + %2         ; ST, ST(1)
        db      0xDD, 0xD9              ; fstp st(1)
        pop     bp
        ret
_as%1:  push    bp
        mov     bp, sp
        fld     qword [bp+4]
        fld     qword [bp+12]
        db      0xDC, 0xC1 + %2         ; ST(1), ST
        db      0xDD, 0xD8              ; fstp st(0)
        pop     bp
        ret
_ap%1:  push    bp
        mov     bp, sp
        fld     qword [bp+4]
        fld     qword [bp+12]
        db      0xDE, 0xC1 + %2         ; ST(1), ST, and pop
        pop     bp
        ret
%endmacro

        ARITH   0, 0
        ARITH   1, 8
        ARITH   4, 32
        ARITH   5, 40
        ARITH   6, 48
        ARITH   7, 56

; stnull(x, p): try to store the double x at ES:p, with the null
; selector in ES.  Nothing can be stored through the null selector: the
; store is a segmentation violation, and fpcheck's handler for the
; signal steps over the instruction's three bytes.
        global  _stnull
_stnull:
        push    bp
        mov     bp, sp
        push    es
        fld     qword [bp+4]
        mov     bx, [bp+12]
        xor     ax, ax
        mov     es, ax
        db      0x26, 0xDD, 0x17        ; fst qword [es:bx]
        pop     es
        db      0xDD, 0xD8              ; fstp st(0)
        pop     bp
        ret
