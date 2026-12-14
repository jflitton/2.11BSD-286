; Make system call 51, which no program makes.  tests/crash has pointed
; system call 51 at a function in no segment, so the kernel faults
; calling that function.
        bits    16
        cpu     286
        segment _TEXT public align=2 class=CODE
        global  _main
_main:  mov     ax, 51
        int     0x30
        ret
