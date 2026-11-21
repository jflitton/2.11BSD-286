; The signal trampoline (NASM): small model, with -DFAR medium, or with
; -DFAR and -DFARDATA large.
; sigaction() gives its address to the kernel.  To deliver a signal, the
; kernel resumes the process here (docs/processes.md).  DX:AX holds the
; handler's address.  The stack holds the signal number, a code, the far
; address of the context to resume, and that context.  Call
; handler(sig, code, scp), then resume the context.

%include "DEFS.inc"

SYS_sigreturn equ 103

        global  __sigtramp

__sigtramp:
        push    ss              ; the handler's data segment, whatever
        pop     ds              ;   the process had in DS
        push    ss
        pop     es
%ifdef FAR
        push    dx              ; the handler, where a far call can find
        push    ax              ;   it, below the arguments
        mov     bx, sp
%ifdef FARDATA
        push    word [bx+10]    ; scp, far
        push    word [bx+8]
        push    word [bx+6]     ; code
        push    word [bx+4]     ; sig
        call    far [bx]
        add     sp, 12
        push    ss              ; the handler may have changed DS
        pop     ds
%else
        push    word [bx+8]     ; scp, near
        push    word [bx+6]     ; code
        push    word [bx+4]     ; sig
        call    far [bx]
        add     sp, 10
%endif
%else
        mov     bx, sp
        push    word [bx+4]     ; scp, near
        push    word [bx+2]     ; code
        push    word [bx]       ; sig
        call    ax
        add     sp, 6
%endif
        mov     bx, sp
        mov     cx, [bx+6]
        mov     bx, [bx+4]
        mov     ax, SYS_sigreturn
        int     0x30
        hlt                     ; the context was refused: nothing to go
                                ;   back to, so fault
