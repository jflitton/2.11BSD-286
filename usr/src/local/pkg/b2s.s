; blake2s_compress (NASM), for pkg's BLAKE2s, in the large model: the
; compression function of blake2s.c in the 286's instructions.  (The
; file is not blake2s.s, as both would make blake2s.o.)  It takes
; one 64-byte block into c->h.
;
; A 32-bit word is two 16-bit ones, the low first, as the C and the
; message have them.  A rotation by 16 bits is a swap of the halves, and
; by 8 a swap of bytes, as below.  12 and 7 are those and a rotation
; through the carry for each bit left over, 4 bits and 1.
;
; The working vector V and the message M are static: pkg hashes one
; thing at a time.  Each G takes its four words of V into registers, a
; in DI:SI, b in BX:AX, c in BP and the high word of c in V, and d in
; DX:CX, and puts them back once, at its end.  b and d need byte
; registers for the rotation by 8.  The ten rounds are written out, so
; each message word is at an address the assembler knows, from RFC
; 7693's table SIGMA: the columns, then the diagonals.  (Not as a macro
; of a round: the system's as reads %10 as %1 and a 0.)
;
; blake2s.c calls this as void blake2s_compress(blake2s_ctx *c, const
; unsigned char *p, int last), with a far call.  c->h, eight 32-bit
; words, comes first in blake2s_ctx, and the count of bytes, c->t, after
; it.  c and p are far pointers.  V, M and the IV are in the program's
; data, which SS names (docs/memory-model.md): DS is set to it for the
; rounds.  DS need not be kept in the large model, but it is kept, as in
; the C library's assembly.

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
        segment _BSS
V:      resw    32              ; v[0..15], 32-bit words
M:      resw    32              ; m[0..15]

; HI:LO rotated left a bit: its top bit goes round through the carry
%macro ROL1 2
        shl     %2, 1
        rcl     %1, 1
        adc     %2, 0
%endmacro

; HI:LO rotated right 8 bits, from bytes H1 H0 L1 L0 to L0 H1 H0 L1:
; ROR8 H1, H0, L1, L0, the byte registers
%macro ROR8 4
        xchg    %3, %4
        xchg    %1, %2
        xchg    %3, %1
%endmacro

; G(a, b, c, d) with message words x and y:
;   a += b + x; d = (d ^ a) ror 16; c += d; b = (b ^ c) ror 12
;   a += b + y; d = (d ^ a) ror 8;  c += d; b = (b ^ c) ror 7
%macro G 6
        mov     si, [V+4*%1]
        mov     di, [V+4*%1+2]
        mov     ax, [V+4*%2]
        mov     bx, [V+4*%2+2]
        mov     bp, [V+4*%3]
        mov     cx, [V+4*%4]
        mov     dx, [V+4*%4+2]
        add     si, ax
        adc     di, bx
        add     si, [M+4*%5]
        adc     di, [M+4*%5+2]
        xor     cx, si
        xor     dx, di
        xchg    cx, dx                  ; ror 16
        add     bp, cx
        adc     [V+4*%3+2], dx
        xor     ax, bp
        xor     bx, [V+4*%3+2]
        xchg    ax, bx                  ; ror 16, then 4 bits left
        ROL1    bx, ax
        ROL1    bx, ax
        ROL1    bx, ax
        ROL1    bx, ax
        add     si, ax
        adc     di, bx
        add     si, [M+4*%6]
        adc     di, [M+4*%6+2]
        xor     cx, si
        xor     dx, di
        ROR8    dh, dl, ch, cl
        add     bp, cx
        adc     [V+4*%3+2], dx
        xor     ax, bp
        xor     bx, [V+4*%3+2]
        ROR8    bh, bl, ah, al          ; ror 8, then a bit left
        ROL1    bx, ax
        mov     [V+4*%1], si
        mov     [V+4*%1+2], di
        mov     [V+4*%2], ax
        mov     [V+4*%2+2], bx
        mov     [V+4*%3], bp
        mov     [V+4*%4], cx
        mov     [V+4*%4+2], dx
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
        push    bp
        ; round 0
        G       0, 4, 8, 12, 0, 1
        G       1, 5, 9, 13, 2, 3
        G       2, 6, 10, 14, 4, 5
        G       3, 7, 11, 15, 6, 7
        G       0, 5, 10, 15, 8, 9
        G       1, 6, 11, 12, 10, 11
        G       2, 7, 8, 13, 12, 13
        G       3, 4, 9, 14, 14, 15
        ; round 1
        G       0, 4, 8, 12, 14, 10
        G       1, 5, 9, 13, 4, 8
        G       2, 6, 10, 14, 9, 15
        G       3, 7, 11, 15, 13, 6
        G       0, 5, 10, 15, 1, 12
        G       1, 6, 11, 12, 0, 2
        G       2, 7, 8, 13, 11, 7
        G       3, 4, 9, 14, 5, 3
        ; round 2
        G       0, 4, 8, 12, 11, 8
        G       1, 5, 9, 13, 12, 0
        G       2, 6, 10, 14, 5, 2
        G       3, 7, 11, 15, 15, 13
        G       0, 5, 10, 15, 10, 14
        G       1, 6, 11, 12, 3, 6
        G       2, 7, 8, 13, 7, 1
        G       3, 4, 9, 14, 9, 4
        ; round 3
        G       0, 4, 8, 12, 7, 9
        G       1, 5, 9, 13, 3, 1
        G       2, 6, 10, 14, 13, 12
        G       3, 7, 11, 15, 11, 14
        G       0, 5, 10, 15, 2, 6
        G       1, 6, 11, 12, 5, 10
        G       2, 7, 8, 13, 4, 0
        G       3, 4, 9, 14, 15, 8
        ; round 4
        G       0, 4, 8, 12, 9, 0
        G       1, 5, 9, 13, 5, 7
        G       2, 6, 10, 14, 2, 4
        G       3, 7, 11, 15, 10, 15
        G       0, 5, 10, 15, 14, 1
        G       1, 6, 11, 12, 11, 12
        G       2, 7, 8, 13, 6, 8
        G       3, 4, 9, 14, 3, 13
        ; round 5
        G       0, 4, 8, 12, 2, 12
        G       1, 5, 9, 13, 6, 10
        G       2, 6, 10, 14, 0, 11
        G       3, 7, 11, 15, 8, 3
        G       0, 5, 10, 15, 4, 13
        G       1, 6, 11, 12, 7, 5
        G       2, 7, 8, 13, 15, 14
        G       3, 4, 9, 14, 1, 9
        ; round 6
        G       0, 4, 8, 12, 12, 5
        G       1, 5, 9, 13, 1, 15
        G       2, 6, 10, 14, 14, 13
        G       3, 7, 11, 15, 4, 10
        G       0, 5, 10, 15, 0, 7
        G       1, 6, 11, 12, 6, 3
        G       2, 7, 8, 13, 9, 2
        G       3, 4, 9, 14, 8, 11
        ; round 7
        G       0, 4, 8, 12, 13, 11
        G       1, 5, 9, 13, 7, 14
        G       2, 6, 10, 14, 12, 1
        G       3, 7, 11, 15, 3, 9
        G       0, 5, 10, 15, 5, 0
        G       1, 6, 11, 12, 15, 4
        G       2, 7, 8, 13, 8, 6
        G       3, 4, 9, 14, 2, 10
        ; round 8
        G       0, 4, 8, 12, 6, 15
        G       1, 5, 9, 13, 14, 9
        G       2, 6, 10, 14, 11, 3
        G       3, 7, 11, 15, 0, 8
        G       0, 5, 10, 15, 12, 2
        G       1, 6, 11, 12, 13, 7
        G       2, 7, 8, 13, 1, 4
        G       3, 4, 9, 14, 10, 5
        ; round 9
        G       0, 4, 8, 12, 10, 2
        G       1, 5, 9, 13, 8, 4
        G       2, 6, 10, 14, 7, 6
        G       3, 7, 11, 15, 1, 5
        G       0, 5, 10, 15, 15, 11
        G       1, 6, 11, 12, 9, 14
        G       2, 7, 8, 13, 3, 12
        G       3, 4, 9, 14, 13, 0
        pop     bp

; c->h[i] ^= v[i] ^ v[i + 8]

        les     bx, [bp+C]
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
