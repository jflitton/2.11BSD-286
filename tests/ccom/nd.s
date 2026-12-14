; The entry to t_nd.c.  t_nd.c is compiled with -nd=ND (tools/ncc -nd),
; so its DS is ND_GROUP, not SS.  This file's t_nd loads DS with
; ND_GROUP and calls the test.  The test's checks come back through
; ndcheck and ndlcheck, which restore the DS that support.c's check and
; lcheck expect, SS in this program, before calling check and lcheck.

        bits    16
        cpu     286

        segment _TEXT public align=2 class=CODE
        segment ND_DATA public align=2 class=FAR_DATA
        segment ND_BSS public align=2 class=FAR_DATA
        group   ND_GROUP ND_DATA ND_BSS

        extern  _nd_t_nd, _check, _lcheck
        global  _t_nd, _ndcheck, _ndlcheck

        segment _TEXT

_t_nd:  push    ds
        mov     ax, ND_GROUP
        mov     ds, ax
        call    _nd_t_nd
        pop     ds
        ret

; ndcheck(line, got, want)
_ndcheck:
        push    bp
        mov     bp, sp
        push    ds
        push    ss
        pop     ds
        push    word [bp+8]
        push    word [bp+6]
        push    word [bp+4]
        call    _check
        add     sp, 6
        pop     ds
        pop     bp
        ret

; ndlcheck(line, got, want), got and want long
_ndlcheck:
        push    bp
        mov     bp, sp
        push    ds
        push    ss
        pop     ds
        push    word [bp+12]
        push    word [bp+10]
        push    word [bp+8]
        push    word [bp+6]
        push    word [bp+4]
        call    _lcheck
        add     sp, 10
        pop     ds
        pop     bp
        ret
