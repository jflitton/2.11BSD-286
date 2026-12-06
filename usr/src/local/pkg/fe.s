; fe_mul and fe_sq (NASM), for pkg's Ed25519, in the large model: the field
; multiplication of ed25519.c in the 286's instructions.
;
; A field element is 16 words, the low word first: a number below 2^256,
; reduced mod p = 2^255 - 19 only when ed25519.c packs it.  MUL multiplies
; two words into DX:AX, so the 512-bit product is 256 of them, where the C
; makes each product a long and calls the library's long multiply.  A
; square takes 136: each product of two different words once, the sum
; doubled, then the 16 squares.  The product's top half is then folded
; into the bottom as 38 times itself, since 2^256 is 38 mod p.  The result
; is below 2^256, and the same, word for word, as the C versions give.
;
; ed25519.c calls these as void fe_mul(gf o, const gf a, const gf b) and
; void fe_sq(gf o, const gf a), with far calls.  o, a and b are far
; pointers.  o may be a or b: the product is made on the stack, and o is
; written only from it.  DS need not be kept in the large model, but it
; is kept, as in the C library's assembly.

        bits    16
        cpu     286

O       equ     6               ; the arguments, from BP: the result,
A       equ     10              ; and the factors
B       equ     14
FRAME   equ     70              ; from SP to BP: the product, DS, DI and SI

        segment fe_TEXT public align=2 class=CODE
        segment _DATA public align=2 class=DATA
        segment _BSS public align=2 class=BSS
        group   DGROUP _DATA _BSS

        segment fe_TEXT

; The product, 32 words, is made at SP, through SS, with DI pointing at
; it.  It starts as 0.  DS:SI points at a, and ES:BX at b.

        global  _fe_mul
_fe_mul:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        sub     sp, 64
        call    zero
        lds     si, [bp+A]
        les     bx, [bp+B]

; A row for each word of a, in BP: its products with the words of b are
; added into the product, a word on from the row before.  CX carries the
; high word of each into the next.

.row:   mov     bp, [si]
        xor     cx, cx
%assign j 0
%rep 16
        mov     ax, [es:bx+j]
        mul     bp
        add     ax, cx
        adc     dx, 0
        add     [ss:di+j], ax
        adc     dx, 0
        mov     cx, dx
%assign j j+2
%endrep
        mov     [ss:di+32], cx
        add     si, 2
        add     di, 2
        mov     ax, sp
        add     ax, 32
        cmp     di, ax
        jae     fold
        jmp     .row

; o = the product's low half + 38 times its high half.  What carries out
; of the top, in CX, is less than 40, and is added again as 38 times
; itself.  If that carries out, o is now small, and 38 more cannot.  DS
; is the stack's here, and ES:DI points at o.

fold:   mov     bp, sp
        add     bp, FRAME
        les     di, [bp+O]
        push    ss
        pop     ds
        mov     si, sp
        mov     bx, 38
        xor     cx, cx
%assign j 0
%rep 16
        mov     ax, [si+32+j]
        mul     bx
        add     ax, [si+j]
        adc     dx, 0
        add     ax, cx
        adc     dx, 0
        mov     [es:di+j], ax
        mov     cx, dx
%assign j j+2
%endrep
        mov     ax, cx
        mul     bx
        add     [es:di], ax
%assign j 2
%rep 15
        adc     word [es:di+j], 0
%assign j j+2
%endrep
        jnc     .out
        add     word [es:di], 38
.out:   add     sp, 64
        pop     ds
        pop     di
        pop     si
        pop     bp
        retf


        global  _fe_sq
_fe_sq:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        sub     sp, 64
        call    zero
        lds     si, [bp+A]

; Each product of two different words, a[i] a[j] with i below j, once.
; Row i adds them in from word 2i + 1.

%assign i 0
%rep 15
        mov     bp, [si+2*i]
        xor     cx, cx
%assign j i+1
%rep 15-i
        mov     ax, [si+2*j]
        mul     bp
        add     ax, cx
        adc     dx, 0
        add     [ss:di+2*(i+j)], ax
        adc     dx, 0
        mov     cx, dx
%assign j j+1
%endrep
        mov     [ss:di+2*(i+16)], cx
%assign i i+1
%endrep

; Twice that, and the square of each word added at word 2i.  A square's
; high word is at most 0FFFEh, so the carry from the word pair below fits
; in it.  CX keeps that carry, as MUL loses the flags.

        shl     word [ss:di+2], 1
%assign k 4
%rep 30
        rcl     word [ss:di+k], 1
%assign k k+2
%endrep
        xor     cx, cx
%assign i 0
%rep 16
        mov     ax, [si+2*i]
        mul     ax
        add     ax, cx
        adc     dx, 0
        add     [ss:di+4*i], ax
        adc     [ss:di+4*i+2], dx
        mov     cx, 0
        adc     cx, 0
%assign i i+1
%endrep
        jmp     fold

; The product, at the caller's SP, set to 0, and DI pointed at it.  ES is
; left as the stack's.

zero:   mov     di, sp
        add     di, 2
        push    ss
        pop     es
        cld
        xor     ax, ax
        mov     cx, 32
        rep stosw
        mov     di, sp
        add     di, 2
        ret
