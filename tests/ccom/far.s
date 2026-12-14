; The two far functions that support.c's fr_func returns to t_far.c.
; They are used when the system's own compiler compiles support.c for
; the small model.  That compiler makes a function far only in a model
; where all functions are far, but t_far.c calls these two functions
; far.

        bits    16
        cpu     286

        segment _TEXT public align=2 class=CODE

        global  _fr_add, _fr_mul

; fr_add(a, b)
_fr_add:
        push    bp
        mov     bp, sp
        mov     ax, word [bp+6]
        add     ax, word [bp+8]
        pop     bp
        retf

; fr_mul(a, b)
_fr_mul:
        push    bp
        mov     bp, sp
        mov     ax, word [bp+6]
        imul    word [bp+8]
        pop     bp
        retf
