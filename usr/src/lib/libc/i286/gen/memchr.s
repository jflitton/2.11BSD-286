; memchr (NASM): small model, with -DFAR medium, or with -DFAR and
; -DFARDATA large (../crt/DEFS.inc).
;
; ../../compat-sys5/memchr.c in assembly.  REPNE SCASB looks for the
; byte.  Return a pointer to the first c in the n bytes at s, or NULL.
; c is taken as an unsigned char, as ANSI has it, so a byte over 127 is
; found: the C version compared it with a signed char, and never found
; one.  n is unsigned, as size_t is.

%include "DEFS.inc"

S       equ     2+RA            ; the arguments, from BP: where to look
C       equ     S+PTRSIZE       ; the byte
N       equ     C+2             ; how many bytes

ENTRY _memchr
        push    bp
        mov     bp, sp
        push    di
        mov     cx, [bp+N]
        jcxz    .none
        LESDI   S
        mov     al, [bp+C]
        repne scasb
        jne     .none
        lea     ax, [di-1]
%ifdef FARDATA
        mov     dx, es
%endif
        jmp     .out
.none:  xor     ax, ax          ; NULL
%ifdef FARDATA
        cwd
%endif
.out:   pop     di
        pop     bp
        RET
