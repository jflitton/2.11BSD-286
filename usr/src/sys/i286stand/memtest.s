; memtest: test the machine's memory.
;
; /boot loads this as it loads a kernel: type memtest at its prompt,
; from the boot diskette or from the system's disk.  It tests the memory
; the BIOS reports: below 640K (INT 12h) and above 1M (INT 15h, AH =
; 88h).  It runs pass after pass, until Esc is pressed on the keyboard
; or arrives on the first serial port.  Esc restarts the machine.  What
; it finds goes to the screen and to the first serial port.
;
; It runs in protected mode with interrupts off.  It reaches the memory
; through a descriptor whose base it moves, in chunks of 64K or less
; that do not cross a 64K boundary.  It leaves out its own code, data
; and stack.  After each pass memtest moves its code, data and stack,
; between where /boot loaded them and the top of the memory below 640K.
; So each pass tests the memory that memtest occupied in the pass
; before.
;
; Each pass runs these tests:
;
;  1. address, A1-A16: each word holds bits 1 to 16 of its own address.
;     All are written, then all are read.  A word that reads another
;     word's value shares that word's place in the memory, or an address
;     line is stuck or shorted.
;  2. address, A8-A23: the same with bits 8 to 23, inverted, for the
;     high address lines.
;  3. March C-, 0000 and FFFF: write 0000 everywhere.  Then up through
;     memory, read 0000 and write FFFF at each word; up, read FFFF and
;     write 0000; down, read 0000 and write FFFF; down, read FFFF and
;     write 0000.  Then read 0000 everywhere.  This finds bits stuck,
;     bits that cannot change, and bits that change when another is
;     written.
;  4. moving inversions, 5555, 3333, 0F0F and 00FF: write the pattern
;     everywhere; up, read it and write its inverse; down, read the
;     inverse and write the pattern; read the pattern everywhere.  With
;     test 3's patterns, these patterns give every two bits of a word the
;     same value once and different values once.
;  5. random data: write a random sequence; read it, writing its
;     inverse; read the inverse.
;  6. block moves: in each chunk, copy one half to the other with
;     rep movsw, up and then down, and check both halves.  The reads
;     and writes come back to back, as fast as the bus takes them.
;  7. bit fade: write 0000, wait 60 seconds, and read it; then the same
;     with FFFF.  Memory that is not refreshed loses what it holds.
;
; A word that does not read what was written is listed, the first 50
; of a pass, as
;
;	test 4: 6A1234 wanted 5555, read 5575, again 5575
;
; with its physical address and what a second read gives: the same for
; a bit that is stuck, the right value for a fault that came and went.
; Every error is counted.  The screen shows the bits that were wrong in
; any word, and the megabytes that had errors.
;
; A parity error (port 61h bit 7) or an I/O channel check (bit 6,
; which a memory card raises on a parity error of its own) is a
; nonmaskable interrupt.  The interrupt is listed with the 64K that was
; being tested when it came.
;
; ld -ms -gdt 1 links memtest: its code segment's selector is then GDT
; slot 1, and its data segment's slot 2.  docs/boot.md says how /boot
; starts memtest.

        bits    16
        cpu     286

BI_SEG  equ     18              ; struct bootinfo (../i286/boot.h): bi_seg,
BS_SIZE equ     8               ;   a struct bootseg for each segment:
BS_LIMIT equ    4               ;   its size less one

NGDT    equ     6               ; null, code, data, screen, W1 and W2
SEL_SCR equ     3 << 3          ; the screen's memory
SEL_W1  equ     4 << 3          ; the chunk being tested
SEL_W2  equ     5 << 3          ; where memtest moves from
%assign NIDT    17              ; the processor's exceptions, 0 to 16
NCHUNK  equ     300             ; chunks at most: 16M is 256
MAXLIST equ     50              ; errors listed in a pass
FADE    equ     60              ; seconds test 7 waits
ROWS    equ     25
LOGTOP  equ     4               ; the screen's first row of the log

        segment _TEXT public align=16 class=CODE
        segment _DATA public align=2 class=DATA
        segment _BSS public align=2 class=BSS
        group   DGROUP _DATA _BSS

; The ops read with lodsw, which is short: the 286 spends most of the
; time of a test fetching its instructions.
;
; One word of a check: the word lodsw reads must be DX.  %1 labels the
; code that reports a word that is not (BAD), and %2 the place that code
; returns to.
%macro  RD 2
        lodsw
        cmp     ax, dx
        jne     %1
%2:
%endmacro

; The same, and then write BX there.  Up through memory, the word just
; read is at SI-2; down, with the direction flag set, at SI+2.
%macro  RWU 2
        lodsw
        cmp     ax, dx
        jne     %1
%2:     mov     [si-2], bx
%endmacro

%macro  RWD 2
        lodsw
        cmp     ax, dx
        jne     %1
%2:     mov     [si+2], bx
%endmacro

; Report the word of an RD, RWU or RWD, which is at %3: it held AX, not
; DX.
%macro  BAD 3
%1:     push    di
        lea     di, %3
        call    fail
        pop     di
        jmp     %2
%endmacro

; The next of a random sequence in AX: xorshift with shifts 7, 9 and 8,
; which goes through every value but 0.  DX is changed.
%macro  NEXT 0
        mov     dx, ax
        shl     dx, 7
        xor     ax, dx
        mov     dl, ah
        shr     dl, 1
        xor     al, dl
        xor     ah, al
%endmacro

; Run the op %1 on every chunk (sweep), with DX = %2 and BX = %3, the
; last chunk first if %4 is 1.
%macro  SWEEP 4
        mov     word [op], %1
        mov     word [want], %2
        mov     word [put], %3
        mov     byte [down], %4
        call    sweep
%endmacro

; Test 4 with one pattern.
%macro  MOVINV 1
        mov     word [pat], %1
        mov     byte [force], 1
        SWEEP   op_fill, %1, 0, 0
        SWEEP   op_rwup, %1, 0xFFFF ^ %1, 0
        SWEEP   op_rwdown, 0xFFFF ^ %1, %1, 1
        SWEEP   op_check, %1, 0, 0
%endmacro

        segment _TEXT

; /boot enters here in real mode (docs/boot.md), with DS the data
; segment and ES:SI its table of where it loaded each segment.
..start:
        cli
        cld
        mov     ax, ds
        mov     ss, ax
        mov     sp, stktop
        mov     ax, [es:si+BI_SEG]
        mov     [codepara], ax
        mov     ax, [es:si+BI_SEG+BS_LIMIT]
        mov     [codelim], ax
        mov     ax, [es:si+BI_SEG+BS_SIZE]
        mov     [datapara], ax
        mov     ax, [es:si+BI_SEG+BS_SIZE+BS_LIMIT]
        mov     [datalim], ax
        sti

; What the BIOS knows: the memory, the screen and the serial port.
        int     0x12
        mov     [basemem], ax
        mov     ah, 0x88
        int     0x15
        jnc     .ext
        xor     ax, ax
.ext:   cmp     ax, 15 * 1024   ; a 286 reaches 16M
        jbe     .ext2
        mov     ax, 15 * 1024
.ext2:  mov     [extmem], ax
        mov     ah, 0x0F
        int     0x10
        mov     word [scrlo], 0x8000
        mov     byte [scrhi], 0x0B
        cmp     al, 7
        jne     .color
        mov     word [scrlo], 0 ; monochrome, at B0000
        jmp     .mode
.color: mov     al, 3           ; 80 by 25 in colour, at B8000
.mode:  xor     ah, ah
        int     0x10
        mov     ah, 1           ; no cursor
        mov     cx, 0x2000
        int     0x10
        push    ds
        xor     ax, ax
        mov     ds, ax
        mov     ax, [0x400]     ; the first serial port's address
        pop     ds
        mov     [com], ax
        cli

; Address line 20, as the kernel switches it (../i286/mch_start.s).
; As there, the PICs are not masked yet when the BIOS is asked.
        mov     cx, 32
        call    a20
        jne     .a20on
        pusha
        push    ds
        push    es
        mov     ax, 0x2401
        int     0x15
        cli
        pop     es
        pop     ds
        popa
        mov     cx, 32
        call    a20
        jne     .a20on
        call    kbwait
        jne     .port92
        mov     al, 0xD1
        out     0x64, al
        call    kbwait
        mov     al, 0xDF
        out     0x60, al
        call    kbwait
        mov     al, 0xFF
        out     0x64, al
        call    kbwait
        call    a20wait
        jne     .a20on
.port92:
        in      al, 0x92
        or      al, 2
        and     al, 0xFE
        out     0x92, al
        call    a20wait
        jne     .a20on
        mov     word [extmem], 0
        mov     byte [noa20], 1
.a20on:

; Mask every interrupt at the PICs too.  IF alone keeps them out, but
; an early 286's POPF can take one that is pending.
        mov     al, 0xFF
        out     0x21, al
        out     0xA1, al

; The diskette drive's motor: the BIOS will not be there to stop it.
        mov     dx, 0x3F2
        mov     al, 0x0C
        out     dx, al

; Whether the clock chip counts in binary or BCD.
        mov     al, 0x0B
        out     0x70, al
        in      al, 0x71
        and     al, 4
        mov     [rtcbin], al

; Parity errors and channel checks: clear the errors that are latched, and
; let new ones be latched.  They may interrupt (port 70h bit 7 clear) only
; in protected mode, once the IDT is there for them (pmode).
        mov     al, 0x8D
        out     0x70, al
        in      al, 0x61
        and     al, 0x03
        or      al, 0x0C
        out     0x61, al
        and     al, 0x03
        out     0x61, al

; Where memtest is, how big memtest is with what lies between its code
; and its data, and where else memtest can be: at the top of the memory
; below 640K, if that place does not overlap where memtest is now.
        mov     ax, [datapara]
        sub     ax, [codepara]
        shl     ax, 4
        mov     [delta], ax
        add     ax, [datalim]
        add     ax, 16
        and     ax, 0xFFF0
        mov     [homesize], ax
        mov     ax, [codepara]
        mov     dx, ax
        shl     ax, 4
        shr     dx, 12
        mov     [homea], ax
        mov     [homea+2], dx
        mov     [home], ax
        mov     [home+2], dx
        mov     ax, [basemem]
        mov     cx, 1024
        mul     cx
        sub     ax, [homesize]
        sbb     dx, 0
        and     ax, 0xFFF0
        mov     [homeb], ax
        mov     [homeb+2], dx
        mov     bx, [homea]
        mov     cx, [homea+2]
        add     bx, [homesize]
        adc     cx, 0
        cmp     dx, cx
        ja      .room
        jb      .noroom
        cmp     ax, bx
        jae     .room
.noroom:
        mov     byte [nomove], 1
.room:

; The descriptors.  The code and data segments must be in slots 1 and
; 2, which are the selectors ld -gdt 1 gave them.
        mov     bx, 1 * 8
        mov     ax, [codelim]
        mov     [gdt+bx], ax
        mov     ax, [homea]
        mov     dx, [homea+2]
        call    setbase
        mov     byte [gdt+bx+5], 0x9A   ; code, present, ring 0
        mov     bx, 2 * 8
        mov     ax, [datalim]
        mov     [gdt+bx], ax
        mov     ax, [homea]
        mov     dx, [homea+2]
        add     ax, [delta]
        adc     dx, 0
        call    setbase
        mov     byte [gdt+bx+5], 0x92   ; data, present, ring 0
        mov     bx, 3 * 8
        mov     word [gdt+bx], ROWS * 160 - 1
        mov     ax, [scrlo]
        mov     dl, [scrhi]
        call    setbase
        mov     byte [gdt+bx+5], 0x92
        mov     word [gdt+4*8], 0xFFFF
        mov     byte [gdt+4*8+5], 0x92
        mov     word [gdt+5*8], 0xFFFF
        mov     byte [gdt+5*8+5], 0x92

; An interrupt gate for each exception: the NMI to nmi, the rest to
; their stubs, which are 8 bytes apart.
        mov     di, idt
        mov     ax, exstubs
        mov     dx, seg nmi
        xor     cx, cx
.idt:   mov     bx, ax
        cmp     cx, 2
        jne     .gate
        mov     bx, nmi
.gate:  mov     [di], bx
        mov     [di+2], dx
        mov     word [di+4], 0x8600     ; interrupt gate, present, ring 0
        mov     word [di+6], 0
        add     di, 8
        add     ax, 8
        inc     cx
        cmp     cx, NIDT
        jb      .idt

        call    tables
        lgdt    [gdtptr]
        lidt    [idtptr]
        smsw    ax
        or      al, 1
        lmsw    ax
        jmp     far pmode       ; empties the prefetch queue and loads CS

pmode:  mov     ax, DGROUP
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        mov     al, 0x0D        ; NMIs may interrupt now
        out     0x70, al
        jmp     main

; Is address line 20 on?  Tests it up to CX times (0 is 65536); ZF clear
; as soon as it is on, set if it never was (../i286/mch_start.s).
a20:    push    ds
        push    es
        push    bx
        xor     ax, ax
        mov     ds, ax
        dec     ax
        mov     es, ax
        mov     bx, [0x7DFE]
        mov     ax, bx
.test:  inc     ax
        mov     [0x7DFE], ax
        out     0x80, al
        cmp     ax, [es:0x7E0E]
        loope   .test
        mov     [0x7DFE], bx    ; (the flags stay as they are)
        pop     bx
        pop     es
        pop     ds
        ret

; The same, for up to 16 x 65536 tests: a few seconds on a slow AT.
a20wait:
        push    dx
        mov     dx, 16
.more:  xor     cx, cx
        call    a20
        jne     .out
        dec     dx
        jnz     .more
.out:   pop     dx
        ret

; Empty the keyboard controller: wait until it has taken the last byte
; sent, and throw away any byte it has for the processor.  ZF set when it
; is empty, clear if it never empties (../i286/mch_start.s).
kbwait: xor     cx, cx
.wait:  out     0x80, al
        in      al, 0x64
        test    al, 1
        jz      .empty
        in      al, 0x60
        jmp     short .next
.empty: test    al, 2
        jz      .out
.next:  loop    .wait
.out:   ret

; Give descriptor BX (its offset in gdt) the base DL:AX.
setbase:
        mov     [gdt+bx+2], ax
        mov     [gdt+bx+4], dl
        ret

; Point gdtptr and idtptr at the tables in the data segment, which is
; at [home] + [delta].
tables: mov     ax, [home]
        mov     dx, [home+2]
        add     ax, [delta]
        adc     dx, 0
        mov     bx, ax
        mov     cx, dx
        add     ax, gdt
        adc     dx, 0
        mov     word [gdtptr], NGDT * 8 - 1
        mov     [gdtptr+2], ax
        mov     [gdtptr+4], dx
        mov     ax, bx
        mov     dx, cx
        add     ax, idt
        adc     dx, 0
        mov     word [idtptr], NIDT * 8 - 1
        mov     [idtptr+2], ax
        mov     [idtptr+4], dx
        ret

; From here on, protected mode: DS, ES and SS hold the data segment,
; except in the ops, where DS and ES hold the chunk's window.
main:   call    rtcsec
        mov     [lastsec], al
        call    clear
        mov     si, s_start
        call    puts
        xor     ax, ax
        xor     dl, dl
        call    hex6
        mov     al, '-'
        call    emit
        mov     ax, [basemem]
        mov     cx, 1024
        mul     cx
        sub     ax, 1
        sbb     dx, 0
        call    hex6
        cmp     word [extmem], 0
        je      .noext
        mov     si, s_and
        call    puts
        xor     ax, ax
        mov     dl, 0x10
        call    hex6
        mov     al, '-'
        call    emit
        mov     ax, [extmem]
        mov     cx, 1024
        mul     cx
        add     dx, 0x10
        sub     ax, 1
        sbb     dx, 0
        call    hex6
.noext: mov     al, 10
        call    emit
        cmp     byte [noa20], 0
        je      .a20
        mov     si, s_noa20
        call    puts
.a20:   cmp     byte [nomove], 0
        je      .moves
        mov     si, s_nomove
        call    puts
        mov     ax, [homea]
        mov     dl, [homea+2]
        call    hex6
        mov     al, '-'
        call    emit
        mov     ax, [homea]
        add     ax, [homesize]
        adc     dl, 0
        sub     ax, 1
        sbb     dl, 0
        call    hex6
        mov     al, 10
        call    emit
.moves: mov     word [pass], 1
        mov     byte [dirty], 1

.pass:  call    mkchunks
        mov     ax, [secs]
        mov     [psecs], ax
        mov     ax, [secs+2]
        mov     [psecs+2], ax
        xor     ax, ax
        mov     [perrs], ax
        mov     [perrs+2], ax
        mov     [pbadbits], ax
        mov     [plisted], ax
        mov     di, pmbs
        mov     cx, 16
        rep stosw
        mov     ax, [nmis]
        mov     [pnmis], ax
        call    test1
        call    test2
        call    test3
        call    test4
        call    test5
        call    test6
        call    test7
        call    summary
        inc     word [pass]
        cmp     byte [nomove], 0
        jne     .pass
        mov     ax, [homeb]     ; to the other place
        mov     dx, [homeb+2]
        mov     bx, [home]
        cmp     bx, [homea]
        jne     .toa
        mov     bx, [home+2]
        cmp     bx, [homea+2]
        je      .move
.toa:   mov     ax, [homea]
        mov     dx, [homea+2]
.move:  call    move
        jmp     .pass

; Move memtest's code and data to DL:AX, and go on there.  The copy is
; made as it stands, stack and all, so the return is to the same place
; in the copy.  The tables in the copy already say where the copy is.  NMIs
; are held off meanwhile: the GDT says memtest is in the copy before
; the copy is made.
move:   mov     cl, al
        mov     al, 0x8D
        out     0x70, al
        mov     al, cl
        mov     cx, [home]
        mov     [gdt+5*8+2], cx         ; W2: from
        mov     cl, [home+2]
        mov     [gdt+5*8+4], cl
        mov     [gdt+4*8+2], ax         ; W1: to
        mov     [gdt+4*8+4], dl
        mov     [home], ax
        mov     [home+2], dx
        mov     bx, 1 * 8
        call    setbase
        add     ax, [delta]
        adc     dx, 0
        mov     bx, 2 * 8
        call    setbase
        call    tables
        mov     cx, [homesize]
        shr     cx, 1
        mov     ax, SEL_W2
        mov     ds, ax
        mov     ax, SEL_W1
        mov     es, ax
        xor     si, si
        xor     di, di
        rep movsw
        lgdt    [ss:gdtptr]
        jmp     far .there      ; loads CS from the new table
.there: mov     ax, DGROUP
        mov     ds, ax
        mov     es, ax
        mov     ss, ax
        lidt    [idtptr]
        mov     al, 0x0D
        out     0x70, al
        ret

; The chunks: the memory below 640K but memtest's own, and that above
; 1M.
mkchunks:
        mov     word [nchunk], 0
        xor     ax, ax
        mov     [rs], ax
        mov     [rs+2], ax
        mov     ax, [home]
        mov     dx, [home+2]
        mov     [re], ax
        mov     [re+2], dx
        call    range
        mov     ax, [home]
        mov     dx, [home+2]
        add     ax, [homesize]
        adc     dx, 0
        mov     [rs], ax
        mov     [rs+2], dx
        mov     ax, [basemem]
        mov     cx, 1024
        mul     cx
        mov     [re], ax
        mov     [re+2], dx
        call    range
        mov     word [rs], 0
        mov     word [rs+2], 0x10
        mov     ax, [extmem]
        mov     cx, 1024
        mul     cx
        add     dx, 0x10
        mov     [re], ax
        mov     [re+2], dx
        call    range
        ret

; Add the memory from [rs] up to [re] to the chunks: a chunk for each
; 64K it reaches into.
range:  mov     ax, [rs]
        mov     dx, [rs+2]
        cmp     dx, [re+2]
        ja      .out
        jb      .part
        mov     cx, [re]
        sub     cx, ax
        jbe     .out
        shr     cx, 1
        call    addchunk
.out:   ret
.part:  mov     cx, ax          ; to the end of this 64K
        neg     cx
        shr     cx, 1
        jnz     .add
        mov     cx, 0x8000
.add:   call    addchunk
        inc     word [rs+2]
        mov     word [rs], 0
        jmp     range

; A chunk of CX words at DL:AX.
addchunk:
        mov     bx, [nchunk]
        cmp     bx, NCHUNK
        jae     .out
        inc     word [nchunk]
        mov     si, bx
        shl     bx, 1
        add     bx, si
        shl     bx, 1
        add     bx, chunk
        mov     [bx], ax
        mov     [bx+2], cx
        mov     [bx+4], dl
.out:   ret

; Point W1 at chunk SI, and note it for fail.
map:    mov     bx, si
        shl     bx, 1
        add     bx, si
        shl     bx, 1
        add     bx, chunk
        mov     ax, [bx]
        mov     [coff], ax
        mov     [gdt+4*8+2], ax
        mov     ax, [bx+2]
        mov     [cnw], ax
        mov     al, [bx+4]
        mov     [cblk], al
        mov     [gdt+4*8+4], al
        ret

; Call [op] for each chunk, the last first if [down] is set.  The op is
; called with DS and ES the chunk's window, SI = DI = 0, CX the chunk's
; words, DX = [want] and BX = [put].  The op may change any register
; but SS and SP, and leaves the direction flag clear.  After each chunk,
; poll.
sweep:  xor     si, si
        cmp     byte [down], 0
        je      .go
        mov     si, [nchunk]
        dec     si
.go:    mov     [cur], si
        call    map
        mov     bp, [op]
        mov     dx, [want]
        mov     bx, [put]
        mov     cx, [cnw]
        mov     ax, SEL_W1
        mov     ds, ax
        mov     es, ax
        xor     si, si
        xor     di, di
        call    bp
        mov     ax, DGROUP
        mov     ds, ax
        mov     es, ax
        inc     word [step]
        call    poll
        mov     si, [cur]
        cmp     byte [down], 0
        jne     .dn
        inc     si
        cmp     si, [nchunk]
        jb      .go
        ret
.dn:    dec     si
        jns     .go
        ret

; Start test AX, named SI, which sweeps CX times.  Row 1 shows it at
; the next poll.
begin:  mov     [tnum], ax
        mov     [tname], si
        mov     ax, [nchunk]
        mul     cx
        mov     [steps], ax
        mov     word [step], 0
        mov     byte [showpat], 0
        mov     byte [force], 1
        ret

test1:  mov     ax, 1
        mov     si, s_t1
        mov     cx, 2
        call    begin
        SWEEP   op_afill, 0, 0, 0
        SWEEP   op_acheck, 0, 0, 0
        ret

test2:  mov     ax, 2
        mov     si, s_t2
        mov     cx, 2
        call    begin
        SWEEP   op_hfill, 0, 0, 0
        SWEEP   op_hcheck, 0, 0, 0
        ret

test3:  mov     ax, 3
        mov     si, s_t3
        mov     cx, 6
        call    begin
        SWEEP   op_fill, 0, 0, 0
        SWEEP   op_rwup, 0, 0xFFFF, 0
        SWEEP   op_rwup, 0xFFFF, 0, 0
        SWEEP   op_rwdown, 0, 0xFFFF, 1
        SWEEP   op_rwdown, 0xFFFF, 0, 1
        SWEEP   op_check, 0, 0, 0
        ret

test4:  mov     ax, 4
        mov     si, s_t4
        mov     cx, 16
        call    begin
        mov     byte [showpat], 1
        MOVINV  0x5555
        MOVINV  0x3333
        MOVINV  0x0F0F
        MOVINV  0x00FF
        ret

; Each pass has its own random sequence.
test5:  mov     ax, 5
        mov     si, s_t5
        mov     cx, 3
        call    begin
        mov     ax, [pass]
        mov     cx, 0x9E37
        mul     cx
        add     ax, 0x2B1D
        or      al, 1
        mov     [rseed], ax
        mov     [rstate], ax
        SWEEP   op_rfill, 0, 0, 0
        mov     ax, [rseed]
        mov     [rstate], ax
        SWEEP   op_rrw, 0, 0, 0
        mov     ax, [rseed]
        mov     [rstate], ax
        SWEEP   op_rcheck, 0, 0, 0
        ret

test6:  mov     ax, 6
        mov     si, s_t6
        mov     cx, 1
        call    begin
        SWEEP   op_block, 0, 0, 0
        ret

test7:  mov     ax, 7
        mov     si, s_t7
        mov     cx, 4
        call    begin
        mov     byte [showpat], 1
        mov     word [pat], 0
        SWEEP   op_fill, 0, 0, 0
        call    hold
        SWEEP   op_check, 0, 0, 0
        mov     word [pat], 0xFFFF
        mov     byte [force], 1
        SWEEP   op_fill, 0xFFFF, 0, 0
        call    hold
        SWEEP   op_check, 0xFFFF, 0, 0
        ret

; Wait FADE seconds, showing how long it has waited.
hold:   mov     ax, [secs]
        mov     [hstart], ax
        mov     byte [holding], 1
.w:     mov     ax, [secs]
        sub     ax, [hstart]
        mov     [held], ax
        cmp     ax, FADE
        jae     .done
        call    poll
        jmp     .w
.done:  mov     byte [holding], 0
        mov     byte [force], 1
        ret

; The ops (sweep).  Each chunk is a multiple of 8 words.

op_fill:
        mov     ax, dx
        rep stosw
        ret

; Read DX everywhere.
op_check:
        shr     cx, 3
.l:
        RD      .b0, .r0
        RD      .b1, .r1
        RD      .b2, .r2
        RD      .b3, .r3
        RD      .b4, .r4
        RD      .b5, .r5
        RD      .b6, .r6
        RD      .b7, .r7
        loop    .l
        ret
        BAD     .b0, .r0, [si-2]
        BAD     .b1, .r1, [si-2]
        BAD     .b2, .r2, [si-2]
        BAD     .b3, .r3, [si-2]
        BAD     .b4, .r4, [si-2]
        BAD     .b5, .r5, [si-2]
        BAD     .b6, .r6, [si-2]
        BAD     .b7, .r7, [si-2]

; Up through the chunk: read DX and write BX at each word.
op_rwup:
        shr     cx, 3
.l:
        RWU     .b0, .r0
        RWU     .b1, .r1
        RWU     .b2, .r2
        RWU     .b3, .r3
        RWU     .b4, .r4
        RWU     .b5, .r5
        RWU     .b6, .r6
        RWU     .b7, .r7
        loop    .l
        ret
        BAD     .b0, .r0, [si-2]
        BAD     .b1, .r1, [si-2]
        BAD     .b2, .r2, [si-2]
        BAD     .b3, .r3, [si-2]
        BAD     .b4, .r4, [si-2]
        BAD     .b5, .r5, [si-2]
        BAD     .b6, .r6, [si-2]
        BAD     .b7, .r7, [si-2]

; The same, down from the chunk's last word.  A chunk of 64K has 8000h
; words, and twice that is 0 here, which is right.  fail clears the
; direction flag for itself.
op_rwdown:
        mov     si, cx
        shl     si, 1
        sub     si, 2
        shr     cx, 3
        std
.l:
        RWD     .b0, .r0
        RWD     .b1, .r1
        RWD     .b2, .r2
        RWD     .b3, .r3
        RWD     .b4, .r4
        RWD     .b5, .r5
        RWD     .b6, .r6
        RWD     .b7, .r7
        loop    .l
        cld
        ret
        BAD     .b0, .r0, [si+2]
        BAD     .b1, .r1, [si+2]
        BAD     .b2, .r2, [si+2]
        BAD     .b3, .r3, [si+2]
        BAD     .b4, .r4, [si+2]
        BAD     .b5, .r5, [si+2]
        BAD     .b6, .r6, [si+2]
        BAD     .b7, .r7, [si+2]

; Test 1: each word gets bits 1 to 16 of its address.  A chunk does not
; cross 64K, so they only count up within it.
op_afill:
        mov     ax, [ss:coff]
        shr     ax, 1
        test    byte [ss:cblk], 1
        jz      .go
        or      ah, 0x80
.go:    shr     cx, 3
.l:
%rep 8
        stosw
        inc     ax
%endrep
        loop    .l
        ret

op_acheck:
        mov     dx, [ss:coff]
        shr     dx, 1
        test    byte [ss:cblk], 1
        jz      .go
        or      dh, 0x80
.go:    shr     cx, 3
.l:
        RD      .b0, .r0
        inc     dx
        RD      .b1, .r1
        inc     dx
        RD      .b2, .r2
        inc     dx
        RD      .b3, .r3
        inc     dx
        RD      .b4, .r4
        inc     dx
        RD      .b5, .r5
        inc     dx
        RD      .b6, .r6
        inc     dx
        RD      .b7, .r7
        inc     dx
        loop    .l
        ret
        BAD     .b0, .r0, [si-2]
        BAD     .b1, .r1, [si-2]
        BAD     .b2, .r2, [si-2]
        BAD     .b3, .r3, [si-2]
        BAD     .b4, .r4, [si-2]
        BAD     .b5, .r5, [si-2]
        BAD     .b6, .r6, [si-2]
        BAD     .b7, .r7, [si-2]

; Test 2: each word gets bits 8 to 23 of its address, inverted.  The 8
; words of a 16-byte line share them.
op_hfill:
        mov     bl, [ss:cblk]
        mov     bp, [ss:coff]
        shr     cx, 3
.l:     lea     ax, [bp+di]
        mov     al, ah
        mov     ah, bl
        not     ax
%rep 8
        stosw
%endrep
        loop    .l
        ret

op_hcheck:
        mov     bl, [ss:cblk]
        mov     bp, [ss:coff]
        shr     cx, 3
.l:     lea     dx, [bp+si]
        mov     dl, dh
        mov     dh, bl
        not     dx
        RD      .b0, .r0
        RD      .b1, .r1
        RD      .b2, .r2
        RD      .b3, .r3
        RD      .b4, .r4
        RD      .b5, .r5
        RD      .b6, .r6
        RD      .b7, .r7
        loop    .l
        ret
        BAD     .b0, .r0, [si-2]
        BAD     .b1, .r1, [si-2]
        BAD     .b2, .r2, [si-2]
        BAD     .b3, .r3, [si-2]
        BAD     .b4, .r4, [si-2]
        BAD     .b5, .r5, [si-2]
        BAD     .b6, .r6, [si-2]
        BAD     .b7, .r7, [si-2]

; Test 5.  The sequence goes on from chunk to chunk in [rstate].
op_rfill:
        mov     ax, [ss:rstate]
.l:     stosw
        NEXT
        loop    .l
        mov     [ss:rstate], ax
        ret

; Read the sequence, and write its inverse.
op_rrw: mov     ax, [ss:rstate]
.l:     mov     bx, [di]
        cmp     bx, ax
        jne     .bad
.back:  not     ax
        mov     [di], ax
        not     ax
        inc     di
        inc     di
        NEXT
        loop    .l
        mov     [ss:rstate], ax
        ret
.bad:   push    ax
        push    dx
        mov     dx, ax
        mov     ax, bx
        call    fail
        pop     dx
        pop     ax
        jmp     .back

; Read the inverse.
op_rcheck:
        mov     ax, [ss:rstate]
.l:     mov     bx, [di]
        not     bx
        cmp     bx, ax
        jne     .bad
.back:  inc     di
        inc     di
        NEXT
        loop    .l
        mov     [ss:rstate], ax
        ret
.bad:   push    ax
        push    dx
        mov     dx, ax
        not     dx
        mov     ax, bx
        not     ax
        call    fail
        pop     dx
        pop     ax
        jmp     .back

; Test 6.  The lower half of the chunk gets a pattern, which is copied up
; to the upper half, and both are checked.  Then the upper half gets the
; pattern's inverse, which is copied down, from the top, and both are
; checked.  BP is the half, in words: a multiple of 4.
op_block:
        mov     bp, cx
        shr     bp, 1
        xor     di, di
        mov     cx, bp
        mov     ax, 1
        call    bfill
        xor     si, si
        mov     di, bp
        shl     di, 1
        mov     cx, bp
        rep movsw
        xor     di, di
        mov     cx, bp
        xor     bx, bx
        call    chkf
        mov     di, bp
        shl     di, 1
        mov     cx, bp
        call    chkf
        mov     di, bp
        shl     di, 1
        mov     cx, bp
        mov     ax, 0xFFFE
        call    bfill
        mov     si, bp          ; the last word of the chunk: for 64K,
        shl     si, 2           ;   0 less 2
        sub     si, 2
        mov     di, bp
        shl     di, 1
        sub     di, 2
        mov     cx, bp
        std
        rep movsw
        cld
        xor     di, di
        mov     cx, bp
        mov     bx, 0xFFFF
        call    chkf
        mov     di, bp
        shl     di, 1
        mov     cx, bp
        call    chkf
        ret

; Write CX words from DI: AX, its inverse, AX, its inverse, then the
; same with AX rotated left one bit, and so on.
bfill:  shr     cx, 2
.l:     stosw
        not     ax
        stosw
        not     ax
        stosw
        not     ax
        stosw
        not     ax
        rol     ax, 1
        loop    .l
        ret

; Check CX words from DI against what bfill writes from 1, inverted if
; BX is FFFF.
chkf:   mov     si, di
        shr     cx, 2
        mov     dx, 1
        xor     dx, bx
.l:     RD      .b0, .r0
        not     dx
        RD      .b1, .r1
        not     dx
        RD      .b2, .r2
        not     dx
        RD      .b3, .r3
        not     dx
        rol     dx, 1
        loop    .l
        ret
        BAD     .b0, .r0, [si-2]
        BAD     .b1, .r1, [si-2]
        BAD     .b2, .r2, [si-2]
        BAD     .b3, .r3, [si-2]

; The word at DI in the chunk's window was read as AX, where DX was
; written.  Count it, and list it if the pass has listed fewer than
; MAXLIST.  Changes no register, nor the direction flag.
fail:   pushf
        cld
        pusha
        push    ds
        push    es
        mov     bx, DGROUP
        mov     ds, bx
        mov     bx, SEL_W1
        mov     es, bx
        mov     bx, [es:di]
        mov     [again], bx
        mov     [got], ax
        mov     [wanted], dx
        mov     [where], di
        add     word [errs], 1
        adc     word [errs+2], 0
        add     word [perrs], 1
        adc     word [perrs+2], 0
        xor     ax, dx
        or      [badbits], ax
        or      [pbadbits], ax
        mov     bl, [cblk]
        shr     bl, 4
        xor     bh, bh
        shl     bx, 1
        cmp     word [mbs+bx], 0xFFFF
        je      .m1
        inc     word [mbs+bx]
.m1:    cmp     word [pmbs+bx], 0xFFFF
        je      .m2
        inc     word [pmbs+bx]
.m2:    mov     byte [dirty], 1
        cmp     word [plisted], MAXLIST
        ja      .out
        inc     word [plisted]          ; (the carry stays as it is)
        jb      .list
        mov     si, s_more
        call    puts
        jmp     .out
.list:  mov     si, s_test
        call    puts
        mov     ax, [tnum]
        call    putdec
        mov     si, s_colon
        call    puts
        mov     ax, [coff]
        add     ax, [where]
        mov     dl, [cblk]
        call    hex6
        mov     si, s_wanted
        call    puts
        mov     ax, [wanted]
        call    hex4
        mov     si, s_read
        call    puts
        mov     ax, [got]
        call    hex4
        mov     si, s_again
        call    puts
        mov     ax, [again]
        call    hex4
        mov     al, 10
        call    emit
.out:   pop     es
        pop     ds
        popa
        popf
        ret

; The end of a pass:
;	pass 3: 0 errors in 0:07:52
;	pass 4: 12 errors in 0:07:53, bits 0020, MB 6 7, 1 NMI
summary:
        mov     si, s_pass
        call    puts
        mov     ax, [pass]
        call    putdec
        mov     si, s_colon
        call    puts
        mov     ax, [perrs]
        mov     dx, [perrs+2]
        call    putdec32
        mov     si, s_errors
        or      dx, dx
        jnz     .s
        cmp     ax, 1
        jne     .s
        mov     si, s_error
.s:     call    puts
        mov     si, s_in
        call    puts
        mov     ax, [secs]
        mov     dx, [secs+2]
        sub     ax, [psecs]
        sbb     dx, [psecs+2]
        call    puttime
        mov     ax, [perrs]
        or      ax, [perrs+2]
        jz      .nmi
        mov     si, s_cbits
        call    puts
        mov     ax, [pbadbits]
        call    hex4
        mov     si, s_cmb
        call    puts
        mov     si, pmbs
        call    mblist
.nmi:   mov     ax, [nmis]
        sub     ax, [pnmis]
        jz      .out
        mov     si, s_comma
        call    puts
        call    putdec
        mov     si, s_nmis
        cmp     ax, 1
        jne     .n
        mov     si, s_nmi1
.n:     call    puts
.out:   mov     al, 10
        call    emit
        ret

; The megabytes whose counts in the table at SI are not 0.
mblist: push    bx
        xor     bx, bx
.l:     cmp     word [si+bx], 0
        je      .n
        mov     al, ' '
        call    emit
        mov     ax, bx
        shr     ax, 1
        call    putdec
.n:     add     bx, 2
        cmp     bx, 32
        jb      .l
        pop     bx
        ret

; Between chunks, and while test 7 waits: keep the time, take a key,
; list an NMI, and bring the screen's status up to date.
poll:   pusha
        call    tick
        call    keys
        call    nmilog
        call    status
        popa
        ret

; Count the seconds the clock chip has gone on since the last call.
tick:   call    rtcsec
        mov     ah, al
        sub     al, [lastsec]
        jz      .out
        jnc     .pos
        add     al, 60
.pos:   mov     [lastsec], ah
        xor     ah, ah
        add     [secs], ax
        adc     word [secs+2], 0
.out:   ret

; The clock chip's seconds, in binary, in AL.  The chip is not read
; while it updates, but a stopped chip may say it is always updating:
; then the chip is read after 10000 tries (../i286/clock.c).
rtcsec: push    cx
        mov     cx, 10000
.uip:   mov     al, 0x0A
        out     0x70, al
        in      al, 0x71
        test    al, 0x80
        loopnz  .uip
        pop     cx
        xor     al, al
        out     0x70, al
        in      al, 0x71
        cmp     byte [rtcbin], 0
        jne     .out
        push    cx
        mov     cl, al
        and     cl, 15
        shr     al, 4
        mov     ah, 10
        mul     ah
        add     al, cl
        pop     cx
.out:   ret

; Esc on the keyboard or the serial port restarts the machine.
keys:   in      al, 0x64
        test    al, 1
        jz      .ser
        mov     ah, al
        in      al, 0x60
        test    ah, 0x20        ; from the mouse
        jnz     .ser
        cmp     al, 1           ; Esc pressed
        je      restart
.ser:   mov     dx, [com]
        or      dx, dx
        jz      .out
        add     dx, 5
        in      al, dx
        test    al, 1
        jz      .out
        sub     dx, 5
        in      al, dx
        cmp     al, 27
        je      restart
.out:   ret

; Restart the machine as the kernel does: the keyboard controller
; pulses the processor's reset line.  The BIOS is told to start afresh
; (CMOS shutdown code 0).
restart:
        mov     al, 0x0F
        out     0x70, al
        xor     al, al
        out     0x71, al
.r:     call    kbwait
        mov     al, 0xFE
        out     0x64, al
        xor     cx, cx
.w:     loop    .w
        jmp     .r

; List an NMI that came since the last call.
nmilog: mov     ax, [nmis]
        cmp     ax, [nmiseen]
        je      .out
        mov     [nmiseen], ax
        mov     byte [dirty], 1
        mov     si, s_nmi
        call    puts
        mov     al, [nmi61]
        mov     si, s_iochk
        test    al, 0x40
        jnz     .say
        mov     si, s_parity
        test    al, 0x80
        jnz     .say
        mov     si, s_other
.say:   call    puts
        mov     si, s_port
        call    puts
        call    hex2
        mov     si, s_in64k
        call    puts
        xor     ax, ax
        mov     dl, [nmiblk]
        call    hex6
        mov     al, 10
        call    emit
.out:   ret

; Rows 1 and 2 of the screen: the test and how far it is, and the
; errors.  Row 1 is written when what it shows has changed.
status: mov     ax, [step]
        mov     cx, 100
        mul     cx
        div     word [steps]
        cmp     byte [force], 0
        jne     .r1
        cmp     ax, [lastpct]
        jne     .r1
        mov     bx, [secs]
        cmp     bx, [lastsecs]
        je      .r2
.r1:    mov     [lastpct], ax
        mov     bx, [secs]
        mov     [lastsecs], bx
        mov     byte [force], 0
        call    row1
.r2:    cmp     byte [dirty], 0
        je      .out
        mov     byte [dirty], 0
        call    row2
.out:   ret

;	pass 1   test 4 of 7: moving inversions, 3333   41%       0:03:12
row1:   mov     ax, 1 * 160
        call    stat
        mov     si, s_pass
        call    puts
        mov     ax, [pass]
        call    putdec
        mov     si, s_gap
        call    puts
        mov     si, s_test
        call    puts
        mov     ax, [tnum]
        call    putdec
        mov     si, s_of
        call    puts
        mov     si, [tname]
        call    puts
        cmp     byte [showpat], 0
        je      .gap
        mov     al, ' '
        call    emit
        mov     ax, [pat]
        call    hex4
.gap:   mov     si, s_gap
        call    puts
        cmp     byte [holding], 0
        jne     .held
        mov     ax, [lastpct]
        call    putdec
        mov     al, '%'
        call    emit
        jmp     .time
.held:  mov     si, s_held
        call    puts
        mov     ax, [held]
        call    putdec
        mov     si, s_secs
        call    puts
.time:  mov     ax, 1 * 160 + 70 * 2
        call    padto
        mov     ax, [secs]
        mov     dx, [secs+2]
        call    puttime
        call    endstat
        ret

;	errors 12   bits 0020   MB 6 7   NMIs 1
row2:   mov     ax, 2 * 160
        call    stat
        mov     si, s_errs
        call    puts
        mov     ax, [errs]
        mov     dx, [errs+2]
        call    putdec32
        or      ax, dx
        jz      .nmi
        mov     si, s_bits
        call    puts
        mov     ax, [badbits]
        call    hex4
        mov     si, s_mb
        call    puts
        mov     si, mbs
        call    mblist
.nmi:   cmp     word [nmis], 0
        je      .out
        mov     si, s_nmis2
        call    puts
        mov     ax, [nmis]
        call putdec
.out:   call    endstat
        ret

; The screen: row 0 says what this is, rows 1 and 2 are the status, row
; 3 is a rule, and the log is below.
clear:  push    es
        mov     ax, SEL_SCR
        mov     es, ax
        xor     di, di
        mov     ax, 0x0720
        mov     cx, ROWS * 80
        rep stosw
        pop     es
        mov     word [lline], LOGTOP * 160
        mov     word [lpos], LOGTOP * 160
        xor     ax, ax
        call    stat
        mov     si, s_head
        call    puts
        mov     ax, 54 * 2
        call    padto
        mov     si, s_esc
        call    puts
        call    endstat
        mov     ax, 3 * 160
        call    stat
        mov     cx, 80
.r:     mov     al, 0xC4
        call    emit
        loop    .r
        mov     byte [tostat], 0
        ret

; Send what follows to the screen at position AX (a byte offset), not
; to the log.
stat:   mov     byte [tostat], 1
        mov     [spos], ax
        ret

; Spaces up to position AX.
padto:  push    ax
.l:     cmp     [spos], ax
        jae     .out
        push    ax
        mov     al, ' '
        call    emit
        pop     ax
        jmp     .l
.out:   pop     ax
        ret

; Spaces to the end of the row, and back to the log.
endstat:
        pusha
.l:     mov     ax, [spos]
        xor     dx, dx
        mov     cx, 160
        div     cx
        or      dx, dx
        jz      .out
        mov     al, ' '
        call    emit
        jmp     .l
.out:   mov     byte [tostat], 0
        popa
        ret

; Write the string at SI.
puts:   push    ax
        push    si
.l:     lodsb
        or      al, al
        jz      .out
        call    emit
        jmp     .l
.out:   pop     si
        pop     ax
        ret

; AX in decimal.
putdec: pusha
        mov     bx, 10
        xor     cx, cx
.d:     xor     dx, dx
        div     bx
        push    dx
        inc     cx
        or      ax, ax
        jnz     .d
.p:     pop     ax
        add     al, '0'
        call    emit
        loop    .p
        popa
        ret

; DX:AX in decimal.
putdec32:
        pusha
        mov     bx, 10
        xor     cx, cx
.d:     mov     si, ax
        mov     ax, dx
        xor     dx, dx
        div     bx
        mov     di, ax
        mov     ax, si
        div     bx
        push    dx
        inc     cx
        mov     dx, di
        mov     si, ax
        or      si, dx
        jnz     .d
.p:     pop     ax
        add     al, '0'
        call    emit
        loop    .p
        popa
        ret

; DX:AX seconds as hours, minutes and seconds: 1:02:03.
puttime:
        pusha
        mov     cx, 3600
        div     cx
        call    putdec
        mov     ax, dx
        mov     cl, 60
        div     cl
        call    colon2
        mov     al, ah
        call    colon2
        popa
        ret

; A colon, then AL as two digits.
colon2: push    ax
        mov     al, ':'
        call    emit
        pop     ax
        push    ax
        xor     ah, ah
        mov     cl, 10
        div     cl
        add     ax, 0x3030
        call    emit
        mov     al, ah
        call    emit
        pop     ax
        ret

; DL:AX, six hex digits.
hex6:   push    ax
        mov     al, dl
        call    hex2
        pop     ax
hex4:   push    ax
        mov     al, ah
        call    hex2
        pop     ax
hex2:   push    ax
        shr     al, 4
        call    hex1
        pop     ax
        push    ax
        and     al, 15
        call    hex1
        pop     ax
        ret
hex1:   add     al, '0'
        cmp     al, '9'
        jbe     emit
        add     al, 'A' - '9' - 1

; Write AL to the log, which is the serial port and the screen below
; row 3, or to the screen's status if [tostat] is set.  A newline is
; 10.  Changes no register.
emit:   pusha
        push    es
        mov     bl, al
        mov     ax, SEL_SCR
        mov     es, ax
        mov     ah, 7
        mov     al, bl
        cmp     byte [tostat], 0
        je      .log
        mov     di, [spos]
        stosw
        mov     [spos], di
        jmp     .out
.log:   call    serput
        cmp     bl, 10
        je      .nl
        mov     di, [lpos]
        stosw
        mov     [lpos], di
        sub     di, [lline]
        cmp     di, 160
        jb      .out
.nl:    mov     di, [lline]
        add     di, 160
        cmp     di, ROWS * 160
        jb      .set
        call    scroll
        mov     di, (ROWS - 1) * 160
.set:   mov     [lline], di
        mov     [lpos], di
.out:   pop     es
        popa
        ret

; Move the log up a row.  ES is the screen.
scroll: push    ds
        mov     ax, SEL_SCR
        mov     ds, ax
        mov     si, (LOGTOP + 1) * 160
        mov     di, LOGTOP * 160
        mov     cx, (ROWS - 1 - LOGTOP) * 80
        rep movsw
        mov     ax, 0x0720
        mov     cx, 80
        rep stosw
        pop     ds
        ret

; BL to the serial port, a newline as CR LF.
serput: mov     dx, [com]
        or      dx, dx
        jz      .out
        cmp     bl, 10
        jne     .one
        mov     al, 13
        call    .send
.one:   mov     al, bl
.send:  push    ax
        add     dx, 5
        xor     cx, cx
.w:     in      al, dx
        test    al, 0x20
        loopz   .w
        sub     dx, 5
        pop     ax
        out     dx, al
.out:   ret

; A nonmaskable interrupt: note it, and what was being tested, for
; nmilog.  Clear the latch that raised it, so that another can.
nmi:    push    ax
        push    ds
        mov     ax, DGROUP
        mov     ds, ax
        in      al, 0x61
        mov     [nmi61], al
        and     al, 0x03
        or      al, 0x0C
        out     0x61, al
        and     al, 0x03
        out     0x61, al
        mov     al, [cblk]
        mov     [nmiblk], al
        inc     word [nmis]
        pop     ds
        pop     ax
        iret

; The other exceptions: memtest's own code or data is wrong.  Say which,
; with the words on the stack: an error code for some, then IP, CS and
; the flags.  Then stop.
        align   8
exstubs:
%assign v 0
%rep NIDT
        push    v
        jmp     exc
        align   8
%assign v v + 1
%endrep

exc:    cld                     ; it may come in a test that runs down
        mov     bp, sp
        mov     ax, DGROUP
        mov     ds, ax
        mov     byte [tostat], 0
        mov     si, s_exc
        call    puts
        mov     ax, [ss:bp]
        call    putdec
        mov     al, ':'
        call    emit
        mov     cx, 4
.w:     add     bp, 2
        mov     al, ' '
        call    emit
        mov     ax, [ss:bp]
        call    hex4
        loop    .w
        mov     al, 10
        call    emit
.stop:  hlt
        jmp     .stop

        segment _DATA

s_head  db      "memtest", 0
s_esc   db      "Esc restarts the machine", 0
s_start db      "memtest: ", 0
s_and   db      " and ", 0
s_noa20 db      "address line 20 does not switch on: memory above 1M is not tested", 10, 0
s_nomove db     "not tested, as memtest is there and has no room to move: ", 0
s_t1    db      "address, A1-A16", 0
s_t2    db      "address, A8-A23", 0
s_t3    db      "March C-, 0000 and FFFF", 0
s_t4    db      "moving inversions,", 0
s_t5    db      "random data", 0
s_t6    db      "block moves", 0
s_t7    db      "bit fade,", 0
s_pass  db      "pass ", 0
s_test  db      "test ", 0
s_of    db      " of 7: ", 0
s_gap   db      "   ", 0
s_held  db      "held ", 0
s_secs  db      " s", 0
s_colon db      ": ", 0
s_comma db      ", ", 0
s_wanted db     " wanted ", 0
s_read  db      ", read ", 0
s_again db      ", again ", 0
s_more  db      "more errors in this pass are counted, not listed", 10, 0
s_errors db     " errors", 0
s_error db      " error", 0
s_in    db      " in ", 0
s_cbits db      ", bits ", 0
s_cmb   db      ", MB", 0
s_nmis  db      " NMIs", 0
s_nmi1  db      " NMI", 0
s_errs  db      "errors ", 0
s_bits  db      "   bits ", 0
s_mb    db      "   MB", 0
s_nmis2 db      "   NMIs ", 0
s_nmi   db      "NMI: ", 0
s_iochk db      "I/O channel check", 0
s_parity db     "parity error", 0
s_other db      "neither parity nor channel check", 0
s_port  db      ", port 61h ", 0
s_in64k db      ", in the 64K at ", 0
s_exc   db      "memtest: processor exception ", 0

        segment _BSS

codepara resw   1               ; where /boot loaded the code,
codelim resw    1               ;   and its size less one
datapara resw   1               ; the same for the data
datalim resw    1
delta   resw    1               ; bytes from the code to the data
homesize resw   1               ; bytes from the code to the data's end
home    resw    2               ; where memtest's code is now,
homea   resw    2               ;   where /boot put it,
homeb   resw    2               ;   and where else it goes
nomove  resb    1               ; there is no room for homeb
noa20   resb    1
basemem resw    1               ; K below 640K
extmem  resw    1               ; K above 1M
scrlo   resw    1               ; the screen's memory
scrhi   resb    1
com     resw    1               ; the serial port, or 0
rtcbin  resb    1               ; the clock chip counts in binary
lastsec resb    1
secs    resw    2               ; seconds since memtest started
psecs   resw    2               ;   when this pass started
hstart  resw    1               ; when test 7 began to wait,
held    resw    1               ;   how long it has waited,
holding resb    1               ;   and whether it is waiting

pass    resw    1
tnum    resw    1               ; the test, its name,
tname   resw    1
pat     resw    1               ;   and its pattern,
showpat resb    1               ;   if it is shown
step    resw    1               ; chunks done in this test,
steps   resw    1               ;   of so many
op      resw    1               ; sweep's op and its arguments
want    resw    1
put     resw    1
down    resb    1
cur     resw    1               ; the chunk, its first byte,
coff    resw    1               ;   bits 0-15,
cblk    resb    1               ;   bits 16-23,
cnw     resw    1               ;   and its words
rseed   resw    1               ; test 5's sequence
rstate  resw    1

errs    resw    2               ; errors,
perrs   resw    2               ;   in this pass,
badbits resw    1               ; the bits wrong,
pbadbits resw   1
mbs     resw    16              ; the errors in each megabyte
pmbs    resw    16
plisted resw    1               ; errors this pass has listed
got     resw    1               ; fail's
wanted  resw    1
again   resw    1
where   resw    1
nmis    resw    1               ; NMIs,
pnmis   resw    1               ;   before this pass,
nmiseen resw    1               ;   listed,
nmi61   resb    1               ;   port 61h at the last,
nmiblk  resb    1               ;   and the 64K being tested

tostat  resb    1               ; emit writes the status,
spos    resw    1               ;   at this byte of the screen
lpos    resw    1               ; the log's next byte of the screen,
lline   resw    1               ;   and its row's first
lastpct resw    1               ; what row 1 shows
lastsecs resw   1
force   resb    1               ; row 1 must be written again
dirty   resb    1               ; row 2 must be written again
rs      resw    2               ; range's
re      resw    2
nchunk  resw    1
        alignb  8
gdt     resb    NGDT * 8
idt     resb    NIDT * 8
gdtptr  resb    6
idtptr  resb    6
chunk   resb    NCHUNK * 6      ; each: bits 0-15, words, bits 16-23
stk     resb    1024
stktop:
