; Exceptions, interrupts and system calls.
;
; Each of the NIDT vectors has a few instructions of its own.  These push
; the vector number and an error code, then jump to the common path.  The
; common path saves the registers, sets DS and ES to the kernel's data
; segment and calls
;
;       trap(frame)             for an exception,
;       syscall(frame)          for the system call vector, or
;       intr(frame)        for a device's interrupt request
;       struct trapframe *frame;
;
; The frame is on the kernel stack, which is in the kernel's data
; segment, so the pointer is an ordinary near one.  Any change the
; function makes in the frame goes back to the interrupted code.
;
; The registers are pushed one by one, not with PUSHA.  This puts the six
; that carry a system call's arguments next to each other, in the order
; of the arguments.  So syscall finds its argument list in the frame,
; with nothing to fetch from the process.
;
; When a process is interrupted, the processor first switches to the
; kernel stack named in the task state segment, which is empty then.  So
; a process's frame is always at the top of its kernel stack.

%include "mch_defs.inc"

        extern  _trap, _syscall, _intr, _ast, _spllower
        extern  _runrun, _cpl, _ipending, _spending, _noproc, _cpu386
        global  _idt, trapret, _intnest
        global  _tr_popes, _tr_popds, _tr_iret
; Nothing links to these.  They are in the symbol table so that a
; profile (tools/kprof.py) charges the code after each label to that
; label, not to the function before it.
        global  vec0, allsys, alltraps, allintr, raise, lower, runpend

        BSS
        global  _intguard, _intstack
_intguard:
        resw    1               ; STKGUARD: the stack must not reach it
        resb    INTSTACK        ; the stack interrupts are handled on
_intstack:
_intnest:
        resw    1               ; not zero: that stack is in use

        TEXT

; The processor pushes an error code itself for these five exceptions.
%define HASERR(v) (v = 8 || (v >= 10 && v <= 13))

; A 386 or a later processor has two segment registers more, FS and GS.
; Each keeps the descriptor it was loaded with until it is loaded again,
; whatever the kernel does to the segment meanwhile.  A process could
; load one, free the segment or have it moved, and still reach the
; memory where the segment was.  The kernel uses neither register and
; saves neither.  So on those processors (cpu386, mch_start.s) every
; entry loads both with the null selector, and whatever a process loaded
; there is gone when the process goes on.  The two instructions are
; given as bytes because a 286's assembler does not have them.  SAVE is
; used once under each of three labels, which keeps .nofs apart.
%macro  SAVE 0
        push    ds
        push    es
        push    ax
        push    bp
        push    di
        push    si
        push    dx
        push    cx
        push    bx
        mov     ax, DGROUP
        mov     ds, ax
        mov     es, ax
        cmp     byte [_cpu386], 0
        je      .nofs
        xor     ax, ax
        db      0x8E, 0xE0      ; mov fs, ax
        db      0x8E, 0xE8      ; mov gs, ax
.nofs:  cld
%endmacro

%assign v 0
%rep NIDT
vec %+ v:
  %if HASERR(v)
  %else
        push    0
  %endif
        push    v
  %if v = T_SYSCALL
        jmp     allsys
  %elif v >= T_IRQ0 && v < T_IRQ0 + 16
        jmp     allintr
  %else
        jmp     alltraps
  %endif
  %assign v v+1
%endrep

allsys: SAVE
        mov     ax, sp
        push    ax
        call    far _syscall
        jmp     short return

alltraps:
        SAVE
        mov     ax, sp
        push    ax
        call    far _trap
return: pop     ax
; Return to where the frame at the top of the stack says.  The start-up
; code comes here to run the first process.  If the frame is a process's,
; the three labelled instructions can fault: on a selector that is no
; longer valid, or on a return address outside its segment.  trap() knows
; them by their addresses.  The first of the three can fault for the
; kernel's own frame too.  The kernel leaves whatever selector it last
; used in ES, and that may have been stale when the interrupt came.
trapret:
        pop     bx
        pop     cx
        pop     dx
        pop     si
        pop     di
        pop     bp
        pop     ax
_tr_popes:
        pop     es
_tr_popds:
        pop     ds
        add     sp, 4           ; the vector and the error code
_tr_iret:
        iret

; A device wants service.  Its handler runs on a separate kernel stack,
; so a process's kernel stack need not have room for every device's
; handler on top of whatever the process was doing.  Interrupts that
; arrive meanwhile stay on that stack.  intr() is called and returns
; with interrupts off, and turns them on in between.
;
; On the way back to a process, if a switch to another process was
; requested (runrun), ast() handles that first.  ast() runs on the
; process's own kernel stack again, with interrupts on.
allintr:
        SAVE
        mov     bx, sp
        inc     word [_intnest]
        cmp     word [_intnest], 1
        jne     .on
        mov     sp, _intstack
.on:    push    bx              ; frame address: saved, and the argument
        call    far _intr
        pop     sp
        dec     word [_intnest]
        jnz     trapret
        mov     bx, sp
        test    byte [bx+TF_CS], 3
        jz      trapret
        cmp     word [_runrun], 0
        je      trapret
        sti
        push    bx
        call    far _ast
        pop     ax
        cli
        jmp     trapret

; Interrupt priority.  cpl is the level.  intr() defers an interrupt
; whose level is not above cpl, and notes it in ipending.  These routines
; raise the level, and return the old level for splx to restore.  C code
; does the same in line (machparam.h).  These are for code that is not
; C.
;
; The network calls these too, with DS set to its own data segment.  So
; they reach the kernel's data through SS, which is always the kernel's
; data segment.
;
; The routines whose names start with an underscore (_splnet() and the
; rest, in C) set the level, lower as well as higher, as the PDP-11's
; routines do.  Upstream calls them where it means that: to let disk
; interrupts in while the disks are brought up to date after a panic
; (boot, tsleep).
%macro  SPL 2
ENTRY %1
        mov     ax, %2
        jmp     short raise
ENTRY _%1
        mov     ax, %2
        jmp     lower
%endmacro

        SPL     splsoftclock, IPL_SOFTCLOCK
        SPL     splnet, IPL_NET
        SPL     splbio, IPL_BIO
        SPL     splimp, IPL_IMP
        SPL     spltty, IPL_TTY
        SPL     spl5, IPL_TTY
        SPL     splclock, IPL_CLOCK
        SPL     splhigh, IPL_HIGH

raise:  cmp     ax, [ss:_cpl]
        jbe     .keep
        xchg    ax, [ss:_cpl]
        retf
.keep:  mov     ax, [ss:_cpl]
        retf

; spl0(): allow all interrupts.  splx(s): restore the level to s.  If
; anything was deferred meanwhile, spllower() runs what the new level
; allows, on the interrupt stack, as if it had just arrived.
ENTRY spl0
ENTRY _spl0
        xor     ax, ax
        jmp     short lower
ENTRY splx
        mov     bx, sp
        mov     ax, [ss:bx+4]
lower:  xchg    ax, [ss:_cpl]
        mov     bx, [ss:_ipending]
        or      bx, [ss:_spending]
        jnz     _splpend
        retf

; splpend(): the level has been set and something was deferred.  Run what
; the level allows.  C has the routines above in line (machparam.h) and
; those call this, just as the routines above jump here.  So splpend
; changes no register but BX and ES.  It cannot restore ES: the caller's
; ES may hold a process's selector, and what runs here may free that
; segment.
ENTRY splpend
        push    ax
        push    cx
        push    dx
        pushf
        cli
        push    ds
        push    ss
        pop     ds
        call    runpend
        pop     ds
        popf
        pop     dx
        pop     cx
        pop     ax
        retf

; Call spllower() on the interrupt stack, unless already on it.  Entered
; and left with interrupts off, and with DS set to the kernel's data
; segment.
runpend:
        mov     bx, sp
        inc     word [_intnest]
        cmp     word [_intnest], 1
        jne     .on
        mov     sp, _intstack
.on:    push    bx
        call    far _spllower
        pop     sp
        dec     word [_intnest]
        ret

; idle(): there is nothing to run, so wait for an interrupt.  Whatever
; level the caller is at, all interrupts are allowed meanwhile, as if by
; spl0.  If nothing was deferred, the processor halts.  STI takes effect
; only after the next instruction, so an interrupt cannot arrive between
; STI and HLT and leave the processor halted with work to do.  noproc
; says that no process is running, so the clock charges the time to no
; process (swtch clears it).
ENTRY idle
        cli
        mov     word [_noproc], 1
        xor     ax, ax
        xchg    ax, [_cpl]
        push    ax
        mov     bx, [_ipending]
        or      bx, [_spending]
        jz      .wait
        call    runpend
        sti
        jmp     short .out
.wait:  sti
        hlt
.out:   pop     ax
        mov     [_cpl], ax
        retf

; The interrupt descriptor table.  Every gate except the system call's
; turns interrupts off.  A process may use that gate and the two for the
; breakpoint and INTO instructions.  INT with any other number is a
; protection fault.
;
; The table is here in the code segment, not in the kernel's data
; segment, where its 392 bytes are needed more.  Nothing writes the
; table, and the processor finds it by its physical address (LIDT,
; mch_start.s), so the segment it is in makes no difference.
        TEXT
        align   2
_idt:
%assign v 0
%rep NIDT
        dw      vec %+ v, seg vec %+ v
  %if v = T_SYSCALL
        db      0, SD_TRAPGATE | SD_USER
  %elif v = T_BPT || v = T_OFLOW
        db      0, SD_INTGATE | SD_USER
  %else
        db      0, SD_INTGATE
  %endif
        dw      0
  %assign v v+1
%endrep
