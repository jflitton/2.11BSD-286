; blake2s_compress (NASM), for pkg's BLAKE2s, in the large model: the
; compression function of blake2s.c in the 286's instructions.  (The
; file is not blake2s.s, as both would make blake2s.o.)  It takes
; one 64-byte block into c->h.
;
; A 32-bit word is two 16-bit ones, the low first, as the C and the
; message have them.  A rotation by 16 bits is a swap of the halves, and
; by 8 a swap of bytes, as below.  12 and 7 are those and a shift of DX:AX
; through the carry for each bit left over, 4 bits and 1.
;
; The working vector V and the message M are static, as are the offsets
; of the message words, round by round, in SIG: pkg hashes one thing at a
; time.  SI walks SIG.
;
; blake2s.c calls this as void blake2s_compress(blake2s_ctx *c, const
; unsigned char *p, int last), with a far call.  c->h, eight 32-bit
; words, comes first in blake2s_ctx, and the count of bytes, c->t, after
; it.  c and p are far pointers.  V, M and the tables are in the
; program's data, which SS names (docs/memory-model.md): DS is set to it
; for the rounds.  DS need not be kept in the large model, but it is
; kept, as in the C library's assembly.

        bits    16
        cpu     286

C       equ     6               ; the arguments, from BP: the context,
P       equ     10              ; the block,
LAST    equ     14              ; and whether it is the last
T       equ     32              ; c->t, in the context

        segment b2s_TEXT public align=2 class=CODE
        segment _DATA public align=2 class=DATA
        segment _BSS public align=2 class=BSS
        group   DGROUP _DATA _BSS

        segment _DATA
IV:
        dw      0xe667, 0x6a09, 0xae85, 0xbb67, 0xf372, 0x3c6e, 0xf53a, 0xa54f
        dw      0x527f, 0x510e, 0x688c, 0x9b05, 0xd9ab, 0x1f83, 0xcd19, 0x5be0
SIG:                            ; 4 times RFC 7693's sigma
        dw      0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60
        dw      56, 40, 16, 32, 36, 60, 52, 24, 4, 48, 0, 8, 44, 28, 20, 12
        dw      44, 32, 48, 0, 20, 8, 60, 52, 40, 56, 12, 24, 28, 4, 36, 16
        dw      28, 36, 12, 4, 52, 48, 44, 56, 8, 24, 20, 40, 16, 0, 60, 32
        dw      36, 0, 20, 28, 8, 16, 40, 60, 56, 4, 44, 48, 24, 32, 12, 52
        dw      8, 48, 24, 40, 0, 44, 32, 12, 16, 52, 28, 20, 60, 56, 4, 36
        dw      48, 20, 4, 60, 56, 52, 16, 40, 0, 28, 24, 12, 36, 8, 32, 44
        dw      52, 44, 28, 56, 48, 4, 12, 36, 20, 0, 60, 16, 32, 24, 8, 40
        dw      24, 60, 56, 36, 44, 12, 0, 32, 48, 8, 52, 28, 4, 16, 40, 20
        dw      40, 8, 32, 16, 28, 24, 4, 20, 60, 44, 36, 56, 12, 48, 52, 0
        segment _BSS
V:      resw    32              ; v[0..15], 32-bit words
M:      resw    32              ; m[0..15]

; DX:AX rotated left a bit, through the carry
%macro ROL1 0
        mov     bx, dx
        shl     bx, 1
        rcl     ax, 1
        rcl     dx, 1
%endmacro

; DX:AX rotated right 8 bits: from bytes DH DL AH AL to AL DH DL AH
%macro ROR8 0
        xchg    ah, al
        xchg    dh, dl
        xchg    ah, dh
%endmacro

; G(a, b, c, d) with the message words at SIG entries 2k and 2k + 1:
;   a += b + x; d = (d ^ a) ror 16; c += d; b = (b ^ c) ror 12
;   a += b + y; d = (d ^ a) ror 8;  c += d; b = (b ^ c) ror 7
%macro G 5
        mov     ax, [V+4*%1]
        mov     dx, [V+4*%1+2]
        add     ax, [V+4*%2]
        adc     dx, [V+4*%2+2]
        mov     bx, [si+4*%5]
        add     ax, [bx+M]
        adc     dx, [bx+M+2]
        mov     [V+4*%1], ax
        mov     [V+4*%1+2], dx
        xor     ax, [V+4*%4]           ; d ^ a, kept with its halves swapped:
        xor     dx, [V+4*%4+2]         ; DX is now the low one
        mov     [V+4*%4], dx
        mov     [V+4*%4+2], ax
        add     dx, [V+4*%3]
        adc     ax, [V+4*%3+2]
        mov     [V+4*%3], dx
        mov     [V+4*%3+2], ax
        xor     dx, [V+4*%2]           ; b ^ c, its halves swapped: AX low
        xor     ax, [V+4*%2+2]         ; again, then 4 bits left
        ROL1
        ROL1
        ROL1
        ROL1
        mov     [V+4*%2], ax
        mov     [V+4*%2+2], dx
        add     ax, [V+4*%1]
        adc     dx, [V+4*%1+2]
        mov     bx, [si+4*%5+2]
        add     ax, [bx+M]
        adc     dx, [bx+M+2]
        mov     [V+4*%1], ax
        mov     [V+4*%1+2], dx
        xor     ax, [V+4*%4]
        xor     dx, [V+4*%4+2]
        ROR8
        mov     [V+4*%4], ax
        mov     [V+4*%4+2], dx
        add     ax, [V+4*%3]
        adc     dx, [V+4*%3+2]
        mov     [V+4*%3], ax
        mov     [V+4*%3+2], dx
        xor     ax, [V+4*%2]
        xor     dx, [V+4*%2+2]
        ROR8
        ROL1
        mov     [V+4*%2], ax
        mov     [V+4*%2+2], dx
%endmacro

        segment b2s_TEXT
        global  _blake2s_compress
_blake2s_compress:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        push    ss                      ; ES: the program's data
        pop     es
        cld
        lds     si, [bp+P]              ; M = the block
        mov     di, M
        mov     cx, 32
        rep movsw
        lds     si, [bp+C]              ; v[0..7] = c->h
        mov     di, V
        mov     cx, 16
        rep movsw
        mov     ax, [si+T-32]           ; c->t, which follows c->h
        mov     dx, [si+T-30]
        push    ss                      ; DS: the program's data, from here
        pop     ds
        mov     si, IV                  ; v[8..15] = the IV
        mov     cx, 16
        rep movsw
        xor     [V+48], ax              ; v[12] ^= c->t
        xor     [V+50], dx
        cmp     word [bp+LAST], 0       ; the last block: v[14] = ~v[14]
        je      .rounds
        not     word [V+56]
        not     word [V+58]
.rounds:
        mov     si, SIG
.round: G       0, 4, 8, 12, 0
        G       1, 5, 9, 13, 1
        G       2, 6, 10, 14, 2
        G       3, 7, 11, 15, 3
        G       0, 5, 10, 15, 4
        G       1, 6, 11, 12, 5
        G       2, 7, 8, 13, 6
        G       3, 4, 9, 14, 7
        add     si, 32
        cmp     si, SIG+320
        jae     .out
        jmp     .round

; c->h[i] ^= v[i] ^ v[i + 8]

.out:   les     bx, [bp+C]
%assign i 0
%rep 16
        mov     ax, [V+2*i]
        xor     ax, [V+2*i+32]
        xor     [es:bx+2*i], ax
%assign i i+1
%endrep
        pop     ds
        pop     di
        pop     si
        pop     bp
        retf
