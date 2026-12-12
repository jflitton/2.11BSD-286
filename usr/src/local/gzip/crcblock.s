; crcblock (NASM), for gunzip, in the small model: the CRC-32 of a block
; of output, as gunzip.c computed it in C, in the 286's instructions.
; The CRC and the tables are kept as low and high words, crc[0] and
; crc[1], crclo and crchi (gunzip.c).  Here the CRC is in DX:AX.
;
; The block is taken two bytes at a time.  The two bytes and the CRC's
; low word choose an entry in each table: crclo1 and crchi1 for the
; first byte, crclo and crchi for the second.  The CRC's high word moves
; down to the low, and the two entries are added.  A byte at a time, the
; CRC was moved down a byte and the loop run for each: a third of the
; time gunzip took.  A byte left over at the end is done that way.
;
; gunzip.c calls this as void crcblock(unsigned crc[2], unsigned char
; *p, unsigned n).

        bits    16
        cpu     286

        segment _TEXT public align=2 class=CODE
        segment _DATA public align=2 class=DATA
        segment _BSS public align=2 class=BSS
        group   DGROUP _DATA _BSS

        extern  _crclo, _crchi, _crclo1, _crchi1

        segment _TEXT
        global  _crcblock
_crcblock:
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     bx, [bp+4]
        mov     ax, [bx]
        mov     dx, [bx+2]
        mov     si, [bp+6]
        mov     cx, [bp+8]
        shr     cx, 1
        jcxz    .odd
.pair:
        xor     ax, [si]
        inc     si
        inc     si
        mov     bl, al
        xor     bh, bh
        add     bx, bx
        mov     al, ah
        xor     ah, ah
        add     ax, ax
        mov     di, ax
        mov     ax, dx
        xor     ax, [_crclo1+bx]
        mov     dx, [_crchi1+bx]
        xor     ax, [_crclo+di]
        xor     dx, [_crchi+di]
        loop    .pair
.odd:
        test    byte [bp+8], 1
        jz      .done
        mov     bl, [si]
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
        mov     bx, [bp+4]
        mov     [bx], ax
        mov     [bx+2], dx
        pop     di
        pop     si
        pop     bp
        ret
