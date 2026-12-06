; crcblock (NASM), for gunzip, in the small model: the CRC-32 of a block
; of output, as gunzip.c computed it in C, in the 286's instructions.
; The CRC and the tables are kept as low and high words, crc[0] and
; crc[1], crclo and crchi (gunzip.c).  Here the CRC is in DX:AX.  For
; each byte, the table entry is the one for the byte and the CRC's low
; byte, and the CRC moves down a byte before the entry is added.
;
; gunzip.c calls this as void crcblock(unsigned crc[2], unsigned char
; *p, unsigned n).

        bits    16
        cpu     286

        segment _TEXT public align=2 class=CODE
        segment _DATA public align=2 class=DATA
        segment _BSS public align=2 class=BSS
        group   DGROUP _DATA _BSS

        extern  _crclo, _crchi

        segment _TEXT
        global  _crcblock
_crcblock:
        push    bp
        mov     bp, sp
        push    si
        mov     bx, [bp+4]
        mov     ax, [bx]
        mov     dx, [bx+2]
        mov     si, [bp+6]
        mov     cx, [bp+8]
        jcxz    .done
.byte:
        mov     bl, [si]
        inc     si
        xor     bl, al
        xor     bh, bh
        add     bx, bx
        mov     al, ah
        mov     ah, dl
        mov     dl, dh
        xor     dh, dh
        xor     ax, [_crclo+bx]
        xor     dx, [_crchi+bx]
        loop    .byte
.done:
        mov     bx, [bp+4]
        mov     [bx], ax
        mov     [bx+2], dx
        pop     si
        pop     bp
        ret
