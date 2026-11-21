; alloca (NASM): small model; with -DFAR, medium; with -DFARDATA as
; well, large, where the pointer it returns is far and the stack is
; reached through SS.  This is for code that the system's own compiler
; compiles (../../../ccom/i286).  The cross compiler has alloca inline
; (<stdlib.h>).
;
; char *alloca(n): n bytes on the caller's stack.  They are freed when
; the caller returns, because the caller restores its stack pointer
; from its frame pointer.
;
; The compiler's functions that use SI and DI save them below their
; local variables, and pop them from the top of the stack before they
; return.  So alloca copies the two words that were there to the top
; again, below the new space.  If they were not saved registers, nothing
; reads the copies.  The caller then pops its argument, so alloca leaves
; a word there for it.
;
; As on the PDP-11, calling alloca in an argument of another call,
; after some of that call's arguments have been pushed, leaves those
; arguments above the new space, where the called function will not
; find them.

%include "DEFS.inc"

ENTRY _alloca
        pop     dx              ; the return address
%ifdef FAR
        pop     cx
%endif
        pop     ax              ; n
        mov     bx, sp          ; the caller's stack, as it will be again
        inc     ax
        and     al, 0xFE
        sub     sp, ax
        mov     ax, sp
%ifdef FARDATA
        push    word [ss:bx+2]  ; SI, if it was saved
        push    word [ss:bx]    ; DI
%else
        push    word [bx+2]     ; SI, if it was saved
        push    word [bx]       ; DI
%endif
        push    ax              ; in place of the argument
%ifdef FAR
        push    cx
%endif
        push    dx
%ifdef FARDATA
        mov     dx, ss
%endif
        RET
