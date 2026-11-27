;
; RELATIONALS ON SETS
;
; The left set and the right set are on the stack, each of the size
; given in the code.  A subop above 10 is one of the IF forms, which
; either falls through or jumps.  The others push true or false.  On
; the PDP-11, lp returned from the comparison into the IF.  Here the
; comparison is a subroutine.
;
_RELT:
        lodsw
        inc     ax
        and     al, 0xFE
        mov     di, sp                  ; the right
        mov     bp, sp
        add     bp, ax                  ; the left
        mov     dx, bp
        add     dx, ax                  ; sp with both sets popped
        shr     ax, 1
        mov     bx, cx
        mov     cx, ax
        cmp     bx, 10
        jg      .1
        call    [cs:bx+settab]
        mov     sp, dx
        push    ax
        NEXT
.1:
        call    [cs:bx+settab-12]
        mov     sp, dx
        test    ax, ax
        jz      .2
        add     si, 2
        NEXT
.2:
        add     si, [si]
        NEXT

        segment _TEXT
settab:
        dw      seteq, setne, setlt, setgt, setle, setge
;
; Each one takes the left set at BP, the right at DI and their size in
; words in CX.  It returns true or false in AX and keeps DX.
;
seteq:
        mov     ax, [bp]
        cmp     ax, [di]
        jne     setf
        add     bp, 2
        add     di, 2
        loop    seteq
        jmp     sett
setne:
        mov     ax, [bp]
        cmp     ax, [di]
        jne     sett
        add     bp, 2
        add     di, 2
        loop    setne
        jmp     setf
setlt:
        xor     bx, bx                  ; whether they differ
.1:
        mov     ax, [di]
        not     ax
        and     ax, [bp]
        jnz     setf
        mov     ax, [bp]
        xor     ax, [di]
        or      bx, ax
        add     bp, 2
        add     di, 2
        loop    .1
        test    bx, bx
        jz      setf
        jmp     sett
setgt:
        xor     bx, bx
.1:
        mov     ax, [bp]
        not     ax
        and     ax, [di]
        jnz     setf
        mov     ax, [bp]
        xor     ax, [di]
        or      bx, ax
        add     bp, 2
        add     di, 2
        loop    .1
        test    bx, bx
        jz      setf
        jmp     sett
setle:
        mov     ax, [di]
        not     ax
        and     ax, [bp]
        jnz     setf
        add     bp, 2
        add     di, 2
        loop    setle
        jmp     sett
setge:
        mov     ax, [bp]
        not     ax
        and     ax, [di]
        jnz     setf
        add     bp, 2
        add     di, 2
        loop    setge
sett:
        mov     ax, 1
        ret
setf:
        xor     ax, ax
        ret
