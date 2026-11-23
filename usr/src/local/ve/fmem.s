; Copy and scan bytes at far addresses, for ve.  This is NASM and
; follows the C library's conventions: small model, or medium model with
; -DFAR.  The text that ve edits is in segments outside the program's
; own (text.c).  C code that moved it a byte at a time through far
; pointers would load a segment register for every byte.
;
;       fcopy(from, to, n)      copy n bytes, starting with the first
;       fmove(from, to, n)      the same, but the two areas may overlap:
;                               if to is higher, copy from the last byte
;                               backwards
;       fscan(p, c, n)          return how many of the n bytes at p come
;                               before the first byte equal to c, or n if
;                               there is none
;       fin(fd, p, n)           read(2) and write(2) with a far p.  The
;       fout(fd, p, n)          library's versions take a far pointer only
;                               in the large model.  These move blocks of
;                               text straight between their segments and
;                               a file.
;
; from, to and p are far pointers: an offset, then a selector.  fscan is
; for the two places where ve looks at every byte: a file as it is read,
; and a line as it is searched.  C would take ten times as long there.

%include "DEFS.inc"

        global  _fcopy, _fmove, _fscan, _fin, _fout
        extern  cerror

SRC     equ     2+RA
DST     equ     2+RA+4
CNT     equ     2+RA+8

_fmove: push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        mov     cx, [bp+CNT]
        les     di, [bp+DST]
        lds     si, [bp+SRC]
        mov     ax, ds
        mov     dx, es
        cmp     ax, dx
        jne     fwd
        cmp     di, si
        jbe     fwd
        add     si, cx
        add     di, cx
        dec     si
        dec     di
        std
        rep     movsb
        cld
        jmp     done

_fcopy: push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        mov     cx, [bp+CNT]
        les     di, [bp+DST]
        lds     si, [bp+SRC]
fwd:    cld
        shr     cx, 1
        rep     movsw
        jnc     done
        movsb
done:   pop     ds
        pop     di
        pop     si
        pop     bp
        RET

_fscan: push    bp
        mov     bp, sp
        push    di
        les     di, [bp+2+RA]
        mov     ax, [bp+2+RA+4]
        mov     cx, [bp+2+RA+6]
        mov     dx, cx
        jcxz    none
        cld
        repne   scasb
        jne     none
        mov     ax, dx
        sub     ax, cx
        dec     ax
        jmp     found
none:   mov     ax, dx
found:  pop     di
        pop     bp
        RET

; A system call takes its number in AX and its arguments in BX, CX, DX
; and SI.  A far pointer fills two of them: the offset, then the
; selector.  The carry flag is set on failure, and cerror then sets
; errno from AX.
_fin:   mov     ax, 3
        jmp     rw
_fout:  mov     ax, 4
rw:     push    bp
        mov     bp, sp
        push    si
        push    di
        mov     bx, [bp+2+RA]
        mov     cx, [bp+2+RA+2]
        mov     dx, [bp+2+RA+4]
        mov     si, [bp+2+RA+6]
        int     0x30
        pop     di
        pop     si
        pop     bp
        jnc     rwok
%ifdef FAR
        jmp     far cerror
%else
        jmp     cerror
%endif
rwok:   RET
