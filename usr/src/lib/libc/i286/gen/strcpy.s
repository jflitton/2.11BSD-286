; strcpy (NASM): small model, with -DFAR medium, or with -DFAR and
; -DFARDATA large (../crt/DEFS.inc).
;
; ../../gen/strcpy.c in assembly, as ../../pdp/gen has it.  REPNE SCASB
; finds the string's length, as in strlen.s, and REP MOVSB copies the
; string with its 0.

%include "DEFS.inc"

S1      equ     2+RA            ; the arguments, from BP: to
S2      equ     S1+PTRSIZE      ; and from

ENTRY _strcpy
        push    bp
        mov     bp, sp
        push    si
        push    di
        SAVEDS
        LESDI   S2
        mov     cx, -1
        xor     al, al
        repne scasb
        not     cx              ; the bytes, and the 0
        LDSSI   S2
        LESDI   S1
        rep movsb
        mov     ax, [bp+S1]
%ifdef FARDATA
        mov     dx, [bp+S1+2]
%endif
        RESTDS
        pop     di
        pop     si
        pop     bp
        RET
