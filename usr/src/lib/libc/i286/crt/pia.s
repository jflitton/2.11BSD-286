; __PIA, __PIS, __PTS and __PTC: arithmetic on huge pointers (NASM), for
; the large model.  The compiler calls these for a pointer declared
; __huge, which points to an object of more than 64K.  Such an object is
; a run of 64K segments whose selectors go up by 8 (segalloc(2)).  So a
; carry out of the offset adds 8 to the selector, where real-mode code
; would add 1000h to the segment.
;
;       __PIA   DX:AX = the pointer DX:AX plus the long CX:BX
;       __PIS   DX:AX = the pointer DX:AX minus the long CX:BX
;       __PTS   DX:AX = the pointer DX:AX minus the pointer CX:BX, a long
;       __PTC   the flags from comparing the pointers DX:AX and CX:BX as
;               unsigned numbers
;
; No other register is changed.

%include "DEFS.inc"

ENTRY __PIS
        push    bx
        push    cx
        not     cx              ; CX:BX = -CX:BX
        neg     bx
        sbb     cx, -1
        jmp     short add

ENTRY __PIA
        push    bx
        push    cx
add:    add     ax, bx
        adc     cx, 0           ; the segments to go up, or down
        shl     cx, 3
        add     dx, cx
        pop     cx
        pop     bx
        RET

ENTRY __PTS
        push    cx
        sub     dx, cx          ; the segments apart: selectors differ by
        sar     dx, 3           ;   8 for each
        sub     ax, bx
        sbb     dx, 0
        pop     cx
        RET

ENTRY __PTC
        cmp     dx, cx
        jne     .done
        cmp     ax, bx
.done:  RET
