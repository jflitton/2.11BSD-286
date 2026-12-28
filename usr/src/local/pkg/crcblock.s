; crcblock (NASM), for pkg, in the large model: the CRC-32 of a block, as
; util.c computes it in C elsewhere, in the 286's instructions.
;
; The CRC is in DX:AX.  The block is taken two bytes at a time, as in
; gunzip's crcblock.s: the two bytes and the CRC's low word choose an
; entry in each table, crclo1 and crchi1 for the first byte, crclo and
; crchi for the second.  The CRC's high word moves down to the low, and
; the two entries are added.
;
; The 286 fetches these instructions more slowly than it runs them, so
; the loop is written out for eight pairs, and each index is made in the
; fewest bytes.  A jump throws away what has been fetched.
;
; util.c calls this as uint32_t crcblock(uint32_t crc, const unsigned
; char *p, unsigned n), with a far call.  p is a far pointer.  The tables
; are in the program's data, which SS names (docs/memory-model.md), and
; DS is set to it.  DS need not be kept in the large model, but it is
; kept, as in the C library's assembly.

        bits    16
        cpu     286

CRC     equ     6               ; the arguments, from BP
P       equ     10
N       equ     14

        segment crc_TEXT public align=2 class=CODE
        segment _DATA public align=2 class=DATA
        segment _BSS public align=2 class=BSS
        group   DGROUP _DATA _BSS

        extern  _crclo, _crchi, _crclo1, _crchi1

; the pair of bytes at SI + %1
%macro PAIR 1
        xor     ax, [es:si+%1]
        mov     bl, ah                  ; BX: the second byte's place
        xor     bh, bh
        add     bx, bx
        xor     ah, ah                  ; DI: the first's
        add     ax, ax
        mov     di, ax
        mov     ax, dx
        xor     ax, [_crclo1+di]
        mov     dx, [_crchi1+di]
        xor     ax, [_crclo+bx]
        xor     dx, [_crchi+bx]
%endmacro

        segment crc_TEXT
        global  _crcblock
_crcblock:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        push    ss
        pop     ds
        mov     ax, [bp+CRC]
        mov     dx, [bp+CRC+2]
        les     si, [bp+P]
        mov     cx, [bp+N]
        shr     cx, 4
        jnz     .sixteen
        jmp     .pairs                  ; too far for the 286's jz
.sixteen:
        PAIR    0
        PAIR    2
        PAIR    4
        PAIR    6
        PAIR    8
        PAIR    10
        PAIR    12
        PAIR    14
        add     si, 16
        dec     cx
        jz      .pairs
        jmp     .sixteen
.pairs:
        mov     cx, [bp+N]
        and     cx, 15
        shr     cx, 1
        jcxz    .odd
.pair:
        PAIR    0
        inc     si
        inc     si
        loop    .pair
.odd:
        test    byte [bp+N], 1
        jz      .done
        mov     bl, [es:si]
        xor     bl, al
        xor     bh, bh
        add     bx, bx
        mov     al, ah
        mov     ah, dl
        mov     dl, dh
        xor     dh, dh
        xor     ax, [_crclo+bx]
        xor     dx, [_crchi+bx]
.done:
        pop     ds
        pop     di
        pop     si
        pop     bp
        retf
