; A program's stack, for the cross compiler's linker (NASM).  Assemble it
; with -DSIZE=n, the stack's size in bytes, and link it just after the
; start-up code, crt0.o, which declares _STACK first in the data
; segment.  So the stack is the bottom of the data segment, below the
; data, as the system's own ld places it (docs/executable-format.md).
; tools/cc does this; ne2aout.py leaves these bytes out of the file.

        segment _STACK public align=2 class=BEGDATA
        group   DGROUP _STACK
        resb    SIZE
