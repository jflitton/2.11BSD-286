; sha256_block (NASM), for pkg's SHA-256, in the small model: sha.c's
; sha256_block in the 286's instructions.  It hashes one 64-byte block
; into c->h.
;
; A 32-bit word is two 16-bit ones, the low first, as the C keeps them.
; The C makes each rotation of a long two shifts of it and an OR, through
; the library's long shifts.  Here a rotation is a word swap for 16 bits,
; and a shift of DX:AX through the carry for each bit left over, using BX
; and nothing else.
;
; The working variables are a window on X, which moves on one 32-bit
; word each round: h is X[r], g X[r+1], and so on to a at X[r+7].  The
; new e is d plus t1, in place, and the new a is X[r+8].  So no variable
; is copied between rounds.  SI is 4r, and reaches X, the schedule W and
; the constants K at once.  W and X are static: pkg hashes one thing at a
; time.
;
; sha.c calls this as void sha256_block(sha256_ctx *c, const unsigned
; char *p).  c->h, eight 32-bit words, is first in sha256_ctx.

        bits    16
        cpu     286

C       equ     4               ; the arguments, from BP: the context,
P       equ     6               ; and the block

        segment _TEXT public align=2 class=CODE
        segment _DATA public align=2 class=DATA
        segment _BSS public align=2 class=BSS
        group   DGROUP _DATA _BSS

        segment _DATA
K:
        dw      0x2f98, 0x428a, 0x4491, 0x7137, 0xfbcf, 0xb5c0, 0xdba5, 0xe9b5
        dw      0xc25b, 0x3956, 0x11f1, 0x59f1, 0x82a4, 0x923f, 0x5ed5, 0xab1c
        dw      0xaa98, 0xd807, 0x5b01, 0x1283, 0x85be, 0x2431, 0x7dc3, 0x550c
        dw      0x5d74, 0x72be, 0xb1fe, 0x80de, 0x06a7, 0x9bdc, 0xf174, 0xc19b
        dw      0x69c1, 0xe49b, 0x4786, 0xefbe, 0x9dc6, 0x0fc1, 0xa1cc, 0x240c
        dw      0x2c6f, 0x2de9, 0x84aa, 0x4a74, 0xa9dc, 0x5cb0, 0x88da, 0x76f9
        dw      0x5152, 0x983e, 0xc66d, 0xa831, 0x27c8, 0xb003, 0x7fc7, 0xbf59
        dw      0x0bf3, 0xc6e0, 0x9147, 0xd5a7, 0x6351, 0x06ca, 0x2967, 0x1429
        dw      0x0a85, 0x27b7, 0x2138, 0x2e1b, 0x6dfc, 0x4d2c, 0x0d13, 0x5338
        dw      0x7354, 0x650a, 0x0abb, 0x766a, 0xc92e, 0x81c2, 0x2c85, 0x9272
        dw      0xe8a1, 0xa2bf, 0x664b, 0xa81a, 0x8b70, 0xc24b, 0x51a3, 0xc76c
        dw      0xe819, 0xd192, 0x0624, 0xd699, 0x3585, 0xf40e, 0xa070, 0x106a
        dw      0xc116, 0x19a4, 0x6c08, 0x1e37, 0x774c, 0x2748, 0xbcb5, 0x34b0
        dw      0x0cb3, 0x391c, 0xaa4a, 0x4ed8, 0xca4f, 0x5b9c, 0x6ff3, 0x682e
        dw      0x82ee, 0x748f, 0x636f, 0x78a5, 0x7814, 0x84c8, 0x0208, 0x8cc7
        dw      0xfffa, 0x90be, 0x6ceb, 0xa450, 0xa3f7, 0xbef9, 0x78f2, 0xc671
        segment _BSS
W:      resw    128             ; the schedule, 64 32-bit words
X:      resw    144             ; the window, 72 32-bit words

; DX:AX rotated right, or left, %1 bits, through the carry
%macro RORB 1
%rep %1
        mov     bx, ax
        shr     bx, 1
        rcr     dx, 1
        rcr     ax, 1
%endrep
%endmacro
%macro ROLB 1
%rep %1
        mov     bx, dx
        shl     bx, 1
        rcl     ax, 1
        rcl     dx, 1
%endrep
%endmacro

        segment _TEXT
        global  _sha256_block
_sha256_block:
        push    bp
        mov     bp, sp
        push    si
        push    di

; W[0..15]: the block, each word big-endian

        mov     bx, [bp+P]
        xor     si, si
.load:  mov     ax, [bx+si]
        xchg    ah, al
        mov     [si+W+2], ax
        mov     ax, [bx+si+2]
        xchg    ah, al
        mov     [si+W], ax
        add     si, 4
        cmp     si, 64
        jb      .load

; W[16..63]: W[i] = s1(W[i-2]) + W[i-7] + s0(W[i-15]) + W[i-16], with
; s0(x) = x ror 7 ^ x ror 18 ^ x >> 3, and s1(x) = x ror 17 ^ x ror 19 ^
; x >> 10.  CX:DI gathers each.

.sched: mov     ax, [si+W-60]
        mov     dx, [si+W-58]
        RORB    7
        mov     di, ax
        mov     cx, dx
        xchg    ax, dx
        ROLB    5
        xor     di, ax
        xor     cx, dx
        mov     ax, [si+W-60]
        mov     dx, [si+W-58]
        shr     dx, 1
        rcr     ax, 1
        shr     dx, 1
        rcr     ax, 1
        shr     dx, 1
        rcr     ax, 1
        xor     di, ax
        xor     cx, dx
        add     di, [si+W-64]
        adc     cx, [si+W-62]
        add     di, [si+W-28]
        adc     cx, [si+W-26]
        mov     [si+W], di
        mov     [si+W+2], cx
        mov     ax, [si+W-8]
        mov     dx, [si+W-6]
        xchg    ax, dx
        RORB    1
        mov     di, ax
        mov     cx, dx
        RORB    2
        xor     di, ax
        xor     cx, dx
        mov     ax, [si+W-8]
        mov     dx, [si+W-6]
        mov     bx, dx
        shl     bx, 6
        shr     ax, 10
        or      ax, bx
        shr     dx, 10
        xor     di, ax
        xor     cx, dx
        add     [si+W], di
        adc     [si+W+2], cx
        add     si, 4
        cmp     si, 256
        jae     .vars
        jmp     .sched

; X[0..7]: h, g, f, e, d, c, b, a, from c->h[7] down to c->h[0]

.vars:  mov     bx, [bp+C]
        mov     si, 28
        xor     di, di
.copy:  mov     ax, [bx+si]
        mov     [di+X], ax
        mov     ax, [bx+si+2]
        mov     [di+X+2], ax
        add     di, 4
        sub     si, 4
        jns     .copy
        xor     si, si

; A round.  h is [si+X], g [si+X+4], f [si+X+8], e [si+X+12], d [si+X+16],
; c [si+X+20], b [si+X+24] and a [si+X+28].
;
;   t1 = h + S1(e) + Ch(e, f, g) + K[r] + W[r]
;   t2 = S0(a) + Maj(a, b, c)
;   d += t1; the new a = t1 + t2
;
; S1(e) = e ror 6 ^ e ror 11 ^ e ror 25, and S0(a) = a ror 2 ^ a ror 13
; ^ a ror 22, each rotation made from the one before.  Ch(e, f, g) is
; ((f ^ g) & e) ^ g, and Maj(a, b, c) is (a & b) | (c & (a | b)).

.round: mov     ax, [si+X+12]
        mov     dx, [si+X+14]
        RORB    6
        mov     di, ax
        mov     cx, dx
        RORB    5
        xor     di, ax
        xor     cx, dx
        xchg    ax, dx
        ROLB    2
        xor     di, ax
        xor     cx, dx
        mov     ax, [si+X+8]
        xor     ax, [si+X+4]
        and     ax, [si+X+12]
        xor     ax, [si+X+4]
        mov     dx, [si+X+10]
        xor     dx, [si+X+6]
        and     dx, [si+X+14]
        xor     dx, [si+X+6]
        add     ax, di
        adc     dx, cx
        add     ax, [si+X]
        adc     dx, [si+X+2]
        add     ax, [si+K]
        adc     dx, [si+K+2]
        add     ax, [si+W]
        adc     dx, [si+W+2]
        add     [si+X+16], ax
        adc     [si+X+18], dx
        mov     [si+X+32], ax
        mov     [si+X+34], dx
        mov     ax, [si+X+28]
        mov     dx, [si+X+30]
        RORB    2
        mov     di, ax
        mov     cx, dx
        xchg    ax, dx
        ROLB    5
        xor     di, ax
        xor     cx, dx
        xchg    ax, dx
        ROLB    7
        xor     di, ax
        xor     cx, dx
        add     [si+X+32], di
        adc     [si+X+34], cx
        mov     ax, [si+X+28]
        mov     bx, ax
        or      ax, [si+X+24]
        and     ax, [si+X+20]
        and     bx, [si+X+24]
        or      ax, bx
        mov     dx, [si+X+30]
        mov     bx, dx
        or      dx, [si+X+26]
        and     dx, [si+X+22]
        and     bx, [si+X+26]
        or      dx, bx
        add     [si+X+32], ax
        adc     [si+X+34], dx
        add     si, 4
        cmp     si, 256
        jae     .sum
        jmp     .round

; c->h[i] += the final a, b, ... h: X[71] down to X[64]

.sum:   mov     bx, [bp+C]
        mov     si, 284
        xor     di, di
.add:   mov     ax, [si+X]
        add     [bx+di], ax
        mov     ax, [si+X+2]
        adc     [bx+di+2], ax
        add     di, 4
        sub     si, 4
        cmp     si, 256
        jae     .add
        pop     di
        pop     si
        pop     bp
        ret
