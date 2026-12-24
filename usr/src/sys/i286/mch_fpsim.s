; Arithmetic on long binary numbers, for the 287 emulator (fpsim.c).
; A number is an array of 16-bit words, least significant first.  The
; emulator's significands are 5 words: the 64 bits of the 287's in
; words 1 to 4, and 16 more bits below them in word 0, for rounding.
; The arrays are in the kernel's data segment, on its stack or in the
; user structure, and are passed as near pointers.  The constants are
; in this code segment, so they take nothing from the data segment.

%include "mch_defs.inc"

        TEXT

; xshr(m, nw, n): shift the nw words at m right by n bits.  Any 1 bit
; shifted out sets bit 0 of m[0], the sticky bit, so that rounding can
; tell an exact result from one that lies between two numbers.  Whole
; words move first, then the rest of n, each word taking bits from the
; word above it.
ENTRY xshr
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     si, [bp+6]              ; m
        mov     cx, [bp+10]             ; n
        mov     ax, [bp+8]
        shl     ax, 4
        cmp     cx, ax
        jbe     .n
        mov     cx, ax                  ; no more than the whole number
.n:     xor     dx, dx                  ; what is shifted out, ORed
        mov     bx, cx
        shr     bx, 4                   ; whole words, w
        jz      .bits
        push    cx
        mov     di, si
        mov     cx, bx
.out:   or      dx, [di]                ; the w words that go
        inc     di
        inc     di
        loop    .out
        mov     cx, [bp+8]
        sub     cx, bx                  ; the words that stay
        push    bx
        mov     bx, si
        jcxz    .fill
.move:  mov     ax, [di]
        mov     [bx], ax
        inc     di
        inc     di
        inc     bx
        inc     bx
        loop    .move
.fill:  pop     cx                      ; w words of 0 above them
.zero:  mov     word [bx], 0
        inc     bx
        inc     bx
        loop    .zero
        pop     cx
        and     cx, 15
.bits:  jcxz    .done
        mov     ax, 0FFFFh
        shl     ax, cl
        not     ax                      ; the low cl bits of m[0] go
        and     ax, [si]
        or      dx, ax
        push    dx
        mov     di, 0FFFFh
        shr     di, cl
        not     di                      ; the high cl bits
        mov     ch, [bp+8]
        xor     bx, bx
.word:  mov     ax, [bx+si]             ; from the bottom word up
        shr     ax, cl
        dec     ch
        jz      .last
        mov     dx, [bx+si+2]           ; with the low bits of the next
        ror     dx, cl
        and     dx, di
        or      ax, dx
        mov     [bx+si], ax
        inc     bx
        inc     bx
        jmp     .word
.last:  mov     [bx+si], ax
        pop     dx
.done:  or      dx, dx
        jz      .ret
        or      word [si], 1
.ret:   pop     di
        pop     si
        pop     bp
        retf

; xshl(m, nw, n): shift the nw words at m left by n bits.
ENTRY xshl
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     si, [bp+6]              ; m
        mov     cx, [bp+10]             ; n
        mov     bx, cx
        shr     bx, 4                   ; whole words, w
        jz      .bits
        mov     ax, [bp+8]
        cmp     bx, ax
        jbe     .w
        mov     bx, ax                  ; no more than the whole number
        xor     cx, cx
.w:     push    cx
        push    bx
        mov     cx, ax
        sub     cx, bx                  ; the words that stay
        mov     di, ax
        dec     di
        shl     di, 1
        add     di, si                  ; the top word
        shl     bx, 1
        neg     bx                      ; each comes from w words below
        jcxz    .fill
.move:  mov     ax, [bx+di]
        mov     [di], ax
        dec     di
        dec     di
        loop    .move
.fill:  pop     cx                      ; w words of 0 below them
.zero:  mov     word [di], 0
        dec     di
        dec     di
        loop    .zero
        pop     cx
        and     cx, 15
.bits:  jcxz    .ret
        mov     di, 0FFFFh
        shl     di, cl
        not     di                      ; the low cl bits
        mov     bx, [bp+8]
        dec     bx
        shl     bx, 1
.word:  mov     ax, [bx+si]             ; from the top word down
        shl     ax, cl
        or      bx, bx
        jz      .last
        mov     dx, [bx+si-2]           ; with the high bits of the next
        rol     dx, cl
        and     dx, di
        or      ax, dx
        mov     [bx+si], ax
        dec     bx
        dec     bx
        jmp     .word
.last:  mov     [bx+si], ax
.ret:   pop     di
        pop     si
        pop     bp
        retf

; xnlz(m, nw): the number of 0 bits above the highest 1 bit of the nw
; words at m: 16 * nw if all are 0.
ENTRY xnlz
        push    bp
        mov     bp, sp
        push    si
        mov     si, [bp+6]
        mov     bx, [bp+8]
        xor     ax, ax
        shl     bx, 1
.word:  sub     bx, 2
        js      .ret                    ; all 0
        mov     dx, [bx+si]
        or      dx, dx
        jnz     .bit
        add     ax, 16
        jmp     .word
.bit:   shl     dx, 1
        jc      .ret
        inc     ax
        jmp     .bit
.ret:   pop     si
        pop     bp
        retf

; xadd(a, b, nw): add the nw words at b to those at a.  Returns the
; carry out of the top word.  xsub(a, b, nw) subtracts b from a and
; returns the borrow.
ENTRY xadd
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     si, [bp+6]
        mov     di, [bp+8]
        mov     cx, [bp+10]
        clc
.add:   mov     ax, [di]
        adc     [si], ax
        inc     si
        inc     si
        inc     di
        inc     di
        loop    .add
        jmp     short xcarry

ENTRY xsub
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     si, [bp+6]
        mov     di, [bp+8]
        mov     cx, [bp+10]
        clc
.sub:   mov     ax, [di]
        sbb     [si], ax
        inc     si
        inc     si
        inc     di
        inc     di
        loop    .sub
xcarry: mov     ax, 0
        adc     ax, 0
        pop     di
        pop     si
        pop     bp
        retf

; xcmp(a, b, nw): compare the nw words at a with those at b, as
; unsigned numbers.  Returns -1, 0 or 1 as a is below, equal to or
; above b.
ENTRY xcmp
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     si, [bp+6]
        mov     di, [bp+8]
        mov     bx, [bp+10]
        shl     bx, 1
        xor     ax, ax
.cmp:   sub     bx, 2
        js      .ret
        mov     dx, [bx+si]
        cmp     dx, [bx+di]
        je      .cmp
        mov     ax, 1
        ja      .ret
        neg     ax
.ret:   pop     di
        pop     si
        pop     bp
        retf

; xmul(p, a, b): the product of the 5-word numbers a and b, in the 10
; words at p.
ENTRY xmul
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     di, [bp+6]
        xor     ax, ax
        mov     cx, 10
.clr:   mov     [di], ax
        inc     di
        inc     di
        loop    .clr
        xor     bx, bx                  ; 2 * i
.outer: mov     si, [bp+8]
        mov     si, [bx+si]             ; a[i]
        or      si, si
        jz      .skip
        mov     di, [bp+6]
        add     di, bx                  ; &p[i]
        push    bx
        xor     bx, bx                  ; 2 * j
        xor     cx, cx                  ; the carry word
.inner: mov     ax, si
        push    di
        mov     di, [bp+10]
        mul     word [bx+di]            ; a[i] * b[j]
        pop     di
        add     ax, cx
        adc     dx, 0
        add     [bx+di], ax
        adc     dx, 0
        mov     cx, dx
        add     bx, 2
        cmp     bx, 10
        jb      .inner
        mov     [bx+di], cx             ; p[i + 5], not written before
        pop     bx
.skip:  add     bx, 2
        cmp     bx, 10
        jb      .outer
        pop     di
        pop     si
        pop     bp
        retf

; xdiv(q, a, b): divide the 5-word significand a by b, both with their
; top bit set.  The quotient, with its top bit worth 1, goes in the 5
; words at q; its lowest bit is set if the remainder is not 0.  A word
; at a time, by Knuth's algorithm D (The Art of Computer Programming,
; volume 2, 4.3.1), with the 286's DIV to estimate each word: a * 2^80
; is divided by b, and the quotient of 81 bits shifted right by one.
XU      equ     -26                     ; u, 11 words: a * 2^80, then the
                                        ; remainder
XV      equ     -36                     ; v, 5 words: b
XQ      equ     -48                     ; the quotient, 6 words
XJ      equ     -50                     ; 2 * j, the quotient word made
ENTRY xdiv
        push    bp
        mov     bp, sp
        push    si
        push    di
        sub     sp, 46
        mov     bx, [bp+8]              ; u = a * 2^80
        xor     si, si
.ua:    mov     word [bp+si+XU], 0
        mov     ax, [bx+si]
        mov     [bp+si+XU+10], ax
        add     si, 2
        cmp     si, 10
        jb      .ua
        mov     word [bp+XU+20], 0
        mov     bx, [bp+10]             ; v = b
        xor     si, si
.vb:    mov     ax, [bx+si]
        mov     [bp+si+XV], ax
        add     si, 2
        cmp     si, 10
        jb      .vb
        mov     word [bp+XJ], 10        ; j from 5 down to 0
.step:  mov     si, [bp+XJ]
        mov     dx, [bp+si+XU+10]       ; the estimate: u[j+5] u[j+4] / v[4]
        mov     ax, [bp+si+XU+8]
        mov     cx, [bp+XV+8]
        cmp     dx, cx
        jae     .big
        div     cx
        mov     di, ax                  ; qhat
        mov     cx, dx                  ; rhat
.test:  mov     ax, di                  ; too big if qhat v[3] is above
        mul     word [bp+XV+6]          ; rhat u[j+3]
        cmp     dx, cx
        jb      .ok
        ja      .less
        cmp     ax, [bp+si+XU+6]
        jbe     .ok
.less:  dec     di
        add     cx, [bp+XV+8]
        jnc     .test                   ; while rhat is a word
        jmp     short .ok
.big:   mov     di, 0FFFFh              ; u[j+5] is v[4]: qhat is the
        mov     cx, ax                  ; largest word, and rhat
        add     cx, [bp+XV+8]           ; u[j+4] + v[4]
        jnc     .test
.ok:    lea     bx, [bp+si+XU]          ; u[j..j+5] -= qhat v
        xor     si, si
        xor     cx, cx                  ; the word carried
.ms:    mov     ax, di
        mul     word [bp+si+XV]
        add     ax, cx
        adc     dx, 0
        sub     [bx+si], ax
        adc     dx, 0
        mov     cx, dx
        add     si, 2
        cmp     si, 10
        jb      .ms
        sub     [bx+si], cx
        jnc     .put
        dec     di                      ; below 0: one v too many
        mov     cx, 5
        xor     si, si
        clc
.back:  mov     ax, [bp+si+XV]
        adc     [bx+si], ax
        inc     si
        inc     si
        loop    .back
        adc     word [bx+si], 0
.put:   mov     si, [bp+XJ]
        mov     [bp+si+XQ], di
        sub     word [bp+XJ], 2
        jns     .step
        xor     ax, ax                  ; the remainder, u[0..4]
        xor     si, si
.rem:   or      ax, [bp+si+XU]
        add     si, 2
        cmp     si, 10
        jb      .rem
        mov     bx, [bp+6]              ; q = the quotient shifted right
        mov     dx, [bp+XQ+10]
        shr     dx, 1
        mov     si, 8
.shift: mov     dx, [bp+si+XQ]
        rcr     dx, 1
        mov     [bx+si], dx
        dec     si
        dec     si
        jns     .shift
        jc      .sticky                 ; the bit shifted out
        or      ax, ax
        jz      .ret
.sticky: or     word [bx], 1
.ret:   lea     sp, [bp-4]
        pop     di
        pop     si
        pop     bp
        retf

; xdivw(m, nw, d): divide the nw words at m by d, in place.  Returns
; the remainder.
ENTRY xdivw
        push    bp
        mov     bp, sp
        push    si
        mov     si, [bp+6]
        mov     bx, [bp+8]
        mov     cx, [bp+10]
        shl     bx, 1
        xor     dx, dx
.div:   sub     bx, 2
        js      .ret
        mov     ax, [bx+si]
        div     cx
        mov     [bx+si], ax
        jmp     .div
.ret:   mov     ax, dx
        pop     si
        pop     bp
        retf

; xmulw(m, nw, d, c): m = m * d + c, for the nw words at m.  Returns
; the word carried out of the top.
ENTRY xmulw
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     si, [bp+6]
        mov     cx, [bp+8]
        mov     di, [bp+12]             ; the carry
.mul:   mov     ax, [si]
        mul     word [bp+10]
        add     ax, di
        adc     dx, 0
        mov     [si], ax
        mov     di, dx
        inc     si
        inc     si
        loop    .mul
        mov     ax, di
        pop     di
        pop     si
        pop     bp
        retf

; fpfast(tf, f): the emulator's fast path.  Runs the 287 instruction at
; the process's CS:IP if it is one of those that compiled programs use
; most, with operands that are 0 or normal numbers and a result that is
; also 0 or normal: loads and stores of short and long reals and of word
; and short integers, the arithmetic and comparisons on them and on the
; registers, and the few others those need.  f is the process's 287 state,
; as FSAVE stores it.  Returns 1 when it has run the instruction, and 0,
; having changed nothing, when fpsim.c is to run it: an instruction not
; among these, or one whose operands or result need the rest of the
; emulator (an empty register, an infinity, a NaN, a denormal, an
; overflow, an underflow, a stack overflow, an exception other than
; precision, an operand out of reach).  fpfast's results match fpsim.c's
; to the bit.
;
; The instruction's bytes come through fpibuf, which fpsim.c's fetch
; shares.  A number being worked on, an X, is fpsim.c's struct xf with
; its exponent biased: 5 words of significand, the lowest a guard word
; for rounding and the highest with its top bit set, then the biased
; exponent, 0 for a 0, then the sign, 0 or 8000h.

        extern  _fpibuf:wrt DGROUP, _fpibase:wrt DGROUP, _fpilen:wrt DGROUP
        extern  _copyin, _copyout

; struct fpstate (fpsim.c)
F_CW    equ     0
F_SW    equ     2
F_TW    equ     4
F_IP    equ     6
F_CS    equ     8
F_DP    equ     10
F_DS    equ     12
F_ST    equ     14                      ; ST(i) at 14 + 10 * i

; struct trapframe (frame.h), the registers an address can use
TF_BX   equ     0
TF_SI   equ     6
TF_DI   equ     8
TF_BP   equ     10
TF_AX   equ     12
TF_ES   equ     14
TF_DS   equ     16
TF_SS   equ     30

; An X
XG      equ     0
XS0     equ     2
XS1     equ     4
XS2     equ     6
XS3     equ     8
XE      equ     10
XSN     equ     12

; fpfast's frame
IP0     equ     -6                      ; the instruction, prefixes first
NIP     equ     -8                      ; the instruction after it
OSEL    equ     -10                     ; its memory operand
OOFF    equ     -12
ESCB    equ     -14                     ; its first byte less D8h
MODRM   equ     -16
INEX    equ     -18                     ; 1 if a result was inexact
CTRL    equ     -20                     ; 1 if it leaves the pointers be
CUR     equ     -22                     ; where in fpibuf decoding is
START   equ     -24                     ; and where it began
RPC     equ     -26                     ; .round's precision: 0, 2 or 3
EMN     equ     -28                     ; and its exponents
EMX     equ     -30
REG     equ     -32                     ; the reg field
MB      equ     -42                     ; a memory operand, 10 bytes
XA      equ     -56
XB      equ     -70
XP      equ     -90                     ; a product, 10 words
FRAME   equ     86

%define FCALL   call far                ; a routine in another file

ENTRY fpfast
        push    bp
        mov     bp, sp
        push    si
        push    di
        sub     sp, FRAME
        mov     si, [bp+6]              ; tf
        mov     di, [bp+8]              ; f
        xor     ax, ax
        mov     [bp+INEX], ax
        mov     [bp+CTRL], ax
        mov     ax, [si+TF_IP]
        mov     [bp+IP0], ax
        mov     bx, ax                  ; 8 bytes or more in fpibuf?
        sub     bx, [_fpibase]
        cmp     bx, [_fpilen]
        jae     .fill
        mov     cx, [_fpilen]
        sub     cx, bx
        cmp     cx, 8
        jae     .have
.fill:  cmp     ax, 0FFF0h
        ja      .no0
        mov     [_fpibase], ax
        mov     word [_fpilen], 0
        mov     cx, 16
        push    cx
        push    ds
        mov     cx, _fpibuf
        push    cx
        push    word [si+TF_CS]
        push    ax
        FCALL   _copyin
        add     sp, 10
        or      ax, ax
        jnz     .no0
        mov     word [_fpilen], 16
        xor     bx, bx
.have:  add     bx, _fpibuf
        mov     [bp+START], bx
        xor     dx, dx                  ; a segment prefix's selector
        mov     cx, 4                   ; at most 4 prefixes
.pfx:   mov     al, [bx]
        cmp     al, 26h
        je      .pes
        cmp     al, 2Eh
        je      .pcs
        cmp     al, 36h
        je      .pss
        cmp     al, 3Eh
        jne     .op
        mov     dx, [si+TF_DS]
        jmp     short .pnext
.pes:   mov     dx, [si+TF_ES]
        jmp     short .pnext
.pcs:   mov     dx, [si+TF_CS]
        jmp     short .pnext
.pss:   mov     dx, [si+TF_SS]
.pnext: or      dx, dx                  ; a prefix with the null selector:
        jz      .no0                    ;   0 in dx would mean no prefix
        inc     bx
        loop    .pfx
.no0:   jmp     .no
.op:    cmp     al, 9Bh                 ; WAIT: nothing to wait for
        jne     .esc
        inc     bx
        mov     [bp+CUR], bx
        mov     byte [bp+CTRL], 1
        jmp     .next
.esc:   mov     ah, al
        and     ah, 0F8h
        cmp     ah, 0D8h
        jne     .no0
        and     ax, 7
        mov     [bp+ESCB], ax
        mov     al, [bx+1]
        mov     [bp+MODRM], ax
        mov     cl, al
        shr     ax, 3
        and     ax, 7
        mov     [bp+REG], ax
        add     bx, 2
        mov     [bp+CUR], bx
        cmp     cl, 0C0h
        jae     .next
        mov     bl, cl                  ; the memory operand's offset
        and     bx, 7
        shl     bx, 1
        jmp     [cs:bx+.eatab]
.eatab: dw      .ea0, .ea1, .ea2, .ea3, .ea4, .ea5, .ea6, .ea7
.ea0:   mov     ax, [si+TF_BX]
        add     ax, [si+TF_SI]
        jmp     short .eds
.ea1:   mov     ax, [si+TF_BX]
        add     ax, [si+TF_DI]
        jmp     short .eds
.ea2:   mov     ax, [si+TF_BP]
        add     ax, [si+TF_SI]
        jmp     short .ess
.ea3:   mov     ax, [si+TF_BP]
        add     ax, [si+TF_DI]
        jmp     short .ess
.ea4:   mov     ax, [si+TF_SI]
        jmp     short .eds
.ea5:   mov     ax, [si+TF_DI]
        jmp     short .eds
.ea6:   test    cl, 0C0h
        jz      .edir
        mov     ax, [si+TF_BP]
        jmp     short .ess
.edir:  mov     bx, [bp+CUR]            ; a 16-bit address alone
        mov     ax, [bx]
        add     word [bp+CUR], 2
        or      dx, dx
        jnz     .edone
        mov     dx, [si+TF_DS]
        jmp     short .edone
.ea7:   mov     ax, [si+TF_BX]
.eds:   or      dx, dx
        jnz     .edisp
        mov     dx, [si+TF_DS]
        jmp     short .edisp
.ess:   or      dx, dx
        jnz     .edisp
        mov     dx, [si+TF_SS]
.edisp: mov     bx, [bp+CUR]
        test    cl, 80h
        jnz     .ed16
        test    cl, 40h
        jz      .edone
        xchg    ax, cx                  ; a signed byte
        mov     al, [bx]
        cbw
        add     ax, cx
        inc     word [bp+CUR]
        jmp     short .edone
.ed16:  add     ax, [bx]
        add     word [bp+CUR], 2
.edone: mov     [bp+OOFF], ax
        mov     [bp+OSEL], dx
.next:  mov     ax, [bp+CUR]            ; where the next one begins
        sub     ax, [bp+START]
        add     ax, [bp+IP0]
        mov     [bp+NIP], ax
        cmp     byte [bp+CTRL], 0
        jne     .ok0
        mov     bx, [bp+ESCB]
        shl     bx, 1
        cmp     byte [bp+MODRM], 0C0h
        jae     .regs
        jmp     [cs:bx+.memtab]
.regs:  jmp     [cs:bx+.regtab]
.ok0:   jmp     .ok
.memtab: dw     .m0, .m1, .m2, .m3, .m4, .m5, .m6, .m7
.regtab: dw     .r0, .r1, .no, .no, .r4, .r5, .r6, .r7

; D8, DA, DC, DE with a memory operand: arithmetic and comparisons
; with a short real, a short integer, a long real, a word integer.
.m0:    mov     cx, 4
        call    .rdop
        lea     bx, [bp+XB]
        call    .um32
        jmp     short .marith
.m2:    mov     cx, 4
        call    .rdop
        lea     bx, [bp+XB]
        call    .ui32
        jmp     short .marith
.m4:    mov     cx, 8
        call    .rdop
        lea     bx, [bp+XB]
        call    .um64
        jmp     short .marith
.m6:    mov     cx, 2
        call    .rdop
        lea     bx, [bp+XB]
        call    .ui16
.marith: lea    bx, [bp+XA]
        xor     cx, cx
        call    .getst
        mov     ax, [bp+REG]
        cmp     ax, 2
        je      .mcom
        cmp     ax, 3
        je      .mcomp
        call    .arith
        xor     cx, cx
        lea     bx, [bp+XA]
        call    .putst
        jmp     .ok
.mcom:  call    .cmp
        jmp     .ok
.mcomp: call    .cmp
        call    .pop
        jmp     .ok

; D9 with a memory operand: FLD, FST, FSTP short real, FLDCW, FSTCW
.m1:    mov     ax, [bp+REG]
        or      ax, ax
        jz      .fld32
        cmp     ax, 2
        je      .fst32
        cmp     ax, 3
        je      .fst32
        cmp     ax, 5
        je      .fldcw
        cmp     ax, 7
        je      .fstcw
.no1:   jmp     .no
.fld32: mov     cx, 4
        call    .rdop
        lea     bx, [bp+XA]
        call    .um32
        jmp     .fldx
.fst32: lea     bx, [bp+XA]
        xor     cx, cx
        call    .getst
        mov     word [bp+RPC], 0
        mov     word [bp+EMN], 16257
        mov     word [bp+EMX], 16510
        call    .round
        mov     ax, [bp+XA+XSN]         ; v1: sign, exponent, high fraction
        mov     cx, [bp+XA+XE]
        jcxz    .s32z
        sub     cx, 16256
        shl     cx, 7
        or      ax, cx
        mov     cx, [bp+XA+XS3]
        mov     dl, ch
        and     dx, 7Fh
        or      ax, dx
        mov     [bp+MB+2], ax
        mov     ch, cl                  ; v0
        mov     cl, [bp+XA+XS2+1]
        mov     [bp+MB], cx
        jmp     short .s32w
.s32z:  mov     [bp+MB+2], ax
        mov     word [bp+MB], 0
.s32w:  mov     cx, 4
        jmp     .stmem
.fldcw: mov     cx, 2
        call    .rdop
        mov     ax, [bp+MB]
        not     ax                      ; no unmasked exception pending
        and     ax, [di+F_SW]
        test    ax, 3Fh
        jnz     .no1
        mov     ax, [bp+MB]
        mov     [di+F_CW], ax
        mov     byte [bp+CTRL], 1
        jmp     .ok
.fstcw: mov     ax, [di+F_CW]
.stw:   mov     [bp+MB], ax
        mov     byte [bp+CTRL], 1
        mov     cx, 2
        call    .wrop
        jmp     .ok

; DB and DF with a memory operand: FILD, FIST, FISTP short and word
; integer.
.m3:    mov     ax, [bp+REG]
        or      ax, ax
        jz      .fild32
        cmp     ax, 2
        je      .fist32
        cmp     ax, 3
        je      .fist32
        jmp     .no
.m7:    mov     ax, [bp+REG]
        or      ax, ax
        jz      .fild16
        cmp     ax, 2
        je      .fist16
        cmp     ax, 3
        je      .fist16
        jmp     .no
.fild32: mov    cx, 4
        call    .rdop
        lea     bx, [bp+XA]
        call    .ui32
        jmp     .fldx
.fild16: mov    cx, 2
        call    .rdop
        lea     bx, [bp+XA]
        call    .ui16
        jmp     .fldx
.fist32: call   .fist
        mov     ax, [bp+XP+6]           ; it must fit in 32 bits
        or      ax, [bp+XP+8]
        jnz     .no2
        mov     ax, [bp+XP+4]
        cmp     ax, 8000h
        jb      .fi32
        jne     .no2
        cmp     word [bp+XP+2], 0       ; -2^31 alone
        jne     .no2
        test    word [bp+XA+XSN], 8000h
        jz      .no2
.fi32:  mov     ax, [bp+XP+2]
        mov     dx, [bp+XP+4]
        test    word [bp+XA+XSN], 8000h
        jz      .fi32p
        not     dx
        neg     ax
        sbb     dx, -1
.fi32p: mov     [bp+MB], ax
        mov     [bp+MB+2], dx
        mov     cx, 4
        jmp     .stmem
.fist16: call   .fist
        mov     ax, [bp+XP+4]           ; it must fit in 16 bits
        or      ax, [bp+XP+6]
        or      ax, [bp+XP+8]
        jnz     .no2
        mov     ax, [bp+XP+2]
        cmp     ax, 8000h
        jb      .fi16
        jne     .no2
        test    word [bp+XA+XSN], 8000h
        jz      .no2
.fi16:  test    word [bp+XA+XSN], 8000h
        jz      .fi16p
        neg     ax
.fi16p: mov     [bp+MB], ax
        mov     cx, 2
        jmp     .stmem
.no2:   jmp     .no

; DD with a memory operand: FLD, FST, FSTP long real, FSTSW
.m5:    mov     ax, [bp+REG]
        or      ax, ax
        jz      .fld64
        cmp     ax, 2
        je      .fst64
        cmp     ax, 3
        je      .fst64
        cmp     ax, 7
        jne     .no2
        mov     ax, [di+F_SW]
        jmp     .stw
.fld64: mov     cx, 8
        call    .rdop
        lea     bx, [bp+XA]
        call    .um64
        jmp     .fldx
.fst64: lea     bx, [bp+XA]
        xor     cx, cx
        call    .getst
        mov     word [bp+RPC], 2
        mov     word [bp+EMN], 15361
        mov     word [bp+EMX], 17406
        call    .round
        mov     ax, [bp+XA+XSN]         ; v3: sign, exponent, high fraction
        mov     cx, [bp+XA+XE]
        jcxz    .s64z
        sub     cx, 15360
        shl     cx, 4
        or      ax, cx
        mov     dx, [bp+XA+XS3]
        mov     cx, dx
        shr     cx, 11
        and     cx, 0Fh
        or      ax, cx
        mov     [bp+MB+6], ax
        shl     dx, 5                   ; v2
        mov     ax, [bp+XA+XS2]
        mov     cx, ax
        shr     cx, 11
        or      dx, cx
        mov     [bp+MB+4], dx
        shl     ax, 5                   ; v1
        mov     dx, [bp+XA+XS1]
        mov     cx, dx
        shr     cx, 11
        or      ax, cx
        mov     [bp+MB+2], ax
        shl     dx, 5                   ; v0
        mov     cx, [bp+XA+XS0]
        shr     cx, 11
        or      dx, cx
        mov     [bp+MB], dx
        jmp     short .s64w
.s64z:  mov     [bp+MB+6], ax
        xor     ax, ax
        mov     [bp+MB], ax
        mov     [bp+MB+2], ax
        mov     [bp+MB+4], ax
.s64w:  mov     cx, 8
        jmp     .stmem

; Store the cx bytes at MB, then pop if the instruction is FSTP or
; FISTP: the reg field is 3.
.stmem: call    .wrop
        cmp     word [bp+REG], 3
        jne     .ok1
        call    .pop
.ok1:   jmp     .ok

; Push XA, for a load.
.fldx:  lea     bx, [bp+XA]
        call    .push
        jmp     .ok

; D8 with a register: ST(0) = ST(0) op ST(i), FCOM and FCOMP ST(i)
.r0:    lea     bx, [bp+XA]
        xor     cx, cx
        call    .getst
        lea     bx, [bp+XB]
        mov     cx, [bp+MODRM]
        and     cx, 7
        call    .getst
        mov     ax, [bp+REG]
        cmp     ax, 2
        je      .mcom
        cmp     ax, 3
        je      .mcomp
        call    .arith
        xor     cx, cx
        lea     bx, [bp+XA]
        call    .putst
        jmp     .ok

; DC and DE with a register: ST(i) = ST(0) op ST(i), the operations
; as fpsim.c's exec gives them, and with DE a pop.  DE D9 is FCOMPP.
.r4:    cmp     word [bp+REG], 2
        je      .no3
        cmp     word [bp+REG], 3
        je      .no3
.rarith: lea    bx, [bp+XA]
        xor     cx, cx
        call    .getst
        lea     bx, [bp+XB]
        mov     cx, [bp+MODRM]
        and     cx, 7
        call    .getst
        call    .arith
        mov     cx, [bp+MODRM]
        and     cx, 7
        lea     bx, [bp+XA]
        call    .putst
        cmp     byte [bp+ESCB], 6
        jne     .ok2
        call    .pop
.ok2:   jmp     .ok
.r6:    cmp     word [bp+REG], 2
        je      .no3
        cmp     word [bp+REG], 3
        jne     .rarith
        cmp     byte [bp+MODRM], 0D9h
        jne     .no3
        lea     bx, [bp+XA]             ; FCOMPP
        xor     cx, cx
        call    .getst
        lea     bx, [bp+XB]
        mov     cx, 1
        call    .getst
        call    .cmp
        call    .pop
        call    .pop
        jmp     .ok
.no3:   jmp     .no

; D9 with a register: FLD ST(i), FXCH, FCHS, FABS, FTST, FLD1, FLDZ,
; FRNDINT
.r1:    mov     al, [bp+MODRM]
        cmp     al, 0C8h
        jb      .fldst
        cmp     al, 0D0h
        jb      .fxch
        cmp     al, 0E0h
        je      .fchs
        cmp     al, 0E1h
        je      .fabs
        cmp     al, 0E4h
        je      .ftst
        cmp     al, 0E8h
        je      .fld1
        cmp     al, 0EEh
        je      .fldz
        cmp     al, 0FCh
        je      .frnd
        jmp     .no
.fldst: mov     cx, [bp+MODRM]          ; push a copy of ST(i)
        and     cx, 7
        call    .tag
        cmp     ax, 3
        je      .no3
        mov     cx, 7
        call    .tag
        cmp     ax, 3
        jne     .no3
        mov     cx, [bp+MODRM]
        and     cx, 7
        call    .streg
        mov     si, bx
        lea     bx, [bp+MB]
        mov     cx, 5
        call    .cpw
        call    .down
        xor     cx, cx
        call    .streg
        lea     si, [bp+MB]
        mov     cx, 5
        call    .cpw
        xor     cx, cx
        jmp     .retag
.fxch:  xor     cx, cx                  ; neither may be empty
        call    .tag
        cmp     ax, 3
        je      .no3
        mov     cx, [bp+MODRM]
        and     cx, 7
        call    .tag
        cmp     ax, 3
        je      .no3
        call    .streg
        mov     si, bx
        xor     cx, cx
        call    .streg
        mov     cx, 5
        call    .swpw
        xor     cx, cx
        call    .retag1
        mov     cx, [bp+MODRM]
        and     cx, 7
        jmp     .retag
.fchs:  call    .st0
        xor     byte [bx+9], 80h
        jmp     .ok
.fabs:  call    .st0
        and     byte [bx+9], 7Fh
        jmp     .ok
.ftst:  lea     bx, [bp+XA]
        xor     cx, cx
        call    .getst
        lea     bx, [bp+XB]
        mov     word [bx+XSN], 0
        call    .xzero
        call    .cmp
        jmp     .ok
.fld1:  lea     bx, [bp+XA]
        mov     word [bx+XSN], 0
        call    .xzero
        mov     word [bx+XS3], 8000h
        mov     word [bx+XE], 16383
        jmp     .fldx
.fldz:  lea     bx, [bp+XA]
        mov     word [bx+XSN], 0
        call    .xzero
        jmp     .fldx
.frnd:  lea     bx, [bp+XA]
        xor     cx, cx
        call    .getst
        cmp     word [bp+XA+XE], 0      ; 0 stays
        je      .ok3
        cmp     word [bp+XA+XE], 16383+63
        jae     .ok3                    ; a whole number already
        call    .toint
        lea     ax, [bp+XP+2]           ; normalize it again
        mov     cx, 4
        push    cx
        push    ax
        FCALL   _xnlz
        add     sp, 4
        cmp     ax, 64
        je      .frz
        push    ax
        mov     cx, 4
        push    cx
        lea     cx, [bp+XP+2]
        push    cx
        FCALL   _xshl
        add     sp, 4
        pop     ax
        mov     cx, 16383+63
        sub     cx, ax
        mov     [bp+XA+XE], cx
        lea     si, [bp+XP+2]
        lea     bx, [bp+XA+XS0]
        mov     cx, 4
        call    .cpw
        jmp     short .frput
.frz:   lea     bx, [bp+XA]
        call    .xzero
.frput: xor     cx, cx
        lea     bx, [bp+XA]
        call    .putst
.ok3:   jmp     .ok

; DD with a register: FST and FSTP ST(i)
.r5:    mov     al, [bp+MODRM]
        cmp     al, 0D0h
        jb      .no4
        cmp     al, 0E0h
        jae     .no4
        call    .st0
        mov     si, bx
        mov     cx, [bp+MODRM]
        and     cx, 7
        call    .streg
        mov     cx, 5
        call    .cpw
        mov     cx, [bp+MODRM]
        and     cx, 7
        call    .retag1
        cmp     byte [bp+MODRM], 0D8h
        jb      .ok4
        call    .pop
.ok4:   jmp     .ok

; .retag: tag ST(cx) by what it holds, as fpsim.c's tagof does, and
; finish.  .retag1 returns instead.
.retag: call    .retag1
        jmp     .ok
.retag1: call   .streg
        mov     ax, [bx+8]
        and     ax, 7FFFh
        jz      .rtz
        mov     dx, 2                   ; an infinity or a NaN
        cmp     ax, 7FFFh
        je      .settag
        xor     dx, dx                  ; valid
        jmp     .settag
.rtz:   mov     ax, [bx]
        or      ax, [bx+2]
        or      ax, [bx+4]
        or      ax, [bx+6]
        mov     dx, 1                   ; 0
        jz      .settag
        inc     dx                      ; a denormal
        jmp     .settag

; .st0: bx = the address of ST(0), or .no if it is empty.
.st0:   xor     cx, cx
        call    .tag
        cmp     ax, 3
        je      .no4
        jmp     .streg

; .cpw: copy cx words from si to bx.  .swpw: swap them.  .swab: swap
; XA and XB.
.cpw:   mov     ax, [si]
        mov     [bx], ax
        inc     si
        inc     si
        inc     bx
        inc     bx
        loop    .cpw
        ret
.swab:  lea     si, [bp+XA]
        lea     bx, [bp+XB]
        mov     cx, 7
.swpw:  mov     ax, [si]
        xchg    ax, [bx]
        mov     [si], ax
        inc     si
        inc     si
        inc     bx
        inc     bx
        loop    .swpw
        ret

; DF with a register: FSTSW AX
.r7:    cmp     byte [bp+MODRM], 0E0h
        jne     .no4
        mov     si, [bp+6]
        mov     ax, [di+F_SW]
        mov     [si+TF_AX], ax
        mov     byte [bp+CTRL], 1
        jmp     .ok
.no4:   jmp     .no

; The instruction has run.  Record where it was, unless it is one that
; leaves that be, set PE if a result was inexact, and step past it.
.ok:    cmp     byte [bp+CTRL], 0
        jne     .okpe
        mov     si, [bp+6]
        mov     ax, [bp+IP0]
        mov     [di+F_IP], ax
        mov     ax, [si+TF_CS]
        mov     [di+F_CS], ax
        cmp     byte [bp+MODRM], 0C0h
        jae     .okpe
        mov     ax, [bp+OOFF]
        mov     [di+F_DP], ax
        mov     ax, [bp+OSEL]
        mov     [di+F_DS], ax
.okpe:  cmp     word [bp+INEX], 0
        je      .okip
        or      word [di+F_SW], 20h
.okip:  mov     si, [bp+6]
        mov     ax, [bp+NIP]
        mov     [si+TF_IP], ax
        mov     ax, 1
        jmp     short .ret
.no:    xor     ax, ax
.ret:   lea     sp, [bp-4]
        pop     di
        pop     si
        pop     bp
        retf

; .rdop: read cx bytes of the memory operand into MB.  .wrop: write cx
; bytes from MB to the memory operand.  Each routine goes to .no if the
; operand runs past 64K or the process cannot reach it.
.rdop:  mov     ax, [bp+OOFF]
        mov     dx, ax
        add     dx, cx
        dec     dx
        cmp     dx, ax
        jb      .no4
        push    cx
        push    ds
        lea     dx, [bp+MB]
        push    dx
        push    word [bp+OSEL]
        push    ax
        FCALL   _copyin
        add     sp, 10
        or      ax, ax
        jnz     .no4
        ret
.wrop:  mov     ax, [bp+OOFF]
        mov     dx, ax
        add     dx, cx
        dec     dx
        cmp     dx, ax
        jb      .no4
        push    cx
        push    word [bp+OSEL]
        push    ax
        push    ds
        lea     dx, [bp+MB]
        push    dx
        FCALL   _copyout
        add     sp, 10
        or      ax, ax
        jnz     .no4
        ret

; Unpacking into the X at bx.  .um32: the short real at MB.  .um64: the
; long real.  .ui16, .ui32: the word and the short integer.
.um32:  mov     ax, [bp+MB+2]
        mov     dx, ax
        and     dx, 8000h
        mov     [bx+XSN], dx
        mov     dx, ax
        shr     dx, 7
        and     dx, 0FFh
        jz      .um32z
        cmp     dx, 0FFh
        je      .no5
        add     dx, 16256
        mov     [bx+XE], dx
        and     ax, 7Fh
        or      al, 80h
        mov     cx, [bp+MB]
        mov     ah, al
        mov     al, ch
        mov     [bx+XS3], ax
        mov     ch, cl
        xor     cl, cl
        mov     [bx+XS2], cx
        xor     ax, ax
        mov     [bx+XS1], ax
        mov     [bx+XS0], ax
        mov     [bx+XG], ax
        ret
.um32z: test    ax, 7Fh
        jnz     .no5
        cmp     word [bp+MB], 0
        jne     .no5
        jmp     .xzero
.um64:  mov     ax, [bp+MB+6]
        mov     dx, ax
        and     dx, 8000h
        mov     [bx+XSN], dx
        mov     dx, ax
        shr     dx, 4
        and     dx, 7FFh
        jz      .um64z
        cmp     dx, 7FFh
        je      .no5
        add     dx, 15360
        mov     [bx+XE], dx
        and     ax, 0Fh                 ; s3: 1, the fraction's top 15 bits
        or      al, 10h
        shl     ax, 11
        mov     dx, [bp+MB+4]
        mov     cx, dx
        shr     cx, 5
        or      ax, cx
        mov     [bx+XS3], ax
        shl     dx, 11                  ; s2
        mov     ax, [bp+MB+2]
        mov     cx, ax
        shr     cx, 5
        or      dx, cx
        mov     [bx+XS2], dx
        shl     ax, 11                  ; s1
        mov     dx, [bp+MB]
        mov     cx, dx
        shr     cx, 5
        or      ax, cx
        mov     [bx+XS1], ax
        shl     dx, 11                  ; s0
        mov     [bx+XS0], dx
        mov     word [bx+XG], 0
        ret
.um64z: test    ax, 0Fh
        jnz     .no5
        mov     ax, [bp+MB]
        or      ax, [bp+MB+2]
        or      ax, [bp+MB+4]
        jnz     .no5
        jmp     .xzero
.no5:   jmp     .no
.ui16:  mov     dx, [bp+MB]             ; the integer in dx:ax, and the
        xor     ax, ax                  ; exponent that makes it its value
        mov     cx, 16383+15
        jmp     short .uisign
.ui32:  mov     ax, [bp+MB]
        mov     dx, [bp+MB+2]
        mov     cx, 16383+31
.uisign: mov    word [bx+XSN], 0
        or      dx, dx
        jns     .uimag
        mov     word [bx+XSN], 8000h
        not     dx
        neg     ax
        sbb     dx, -1
.uimag: mov     [bx+XE], cx
        mov     cx, dx
        or      cx, ax
        jz      .xzero
        or      dx, dx
        jnz     .uinorm
        xchg    ax, dx
        sub     word [bx+XE], 16
.uinorm: or     dx, dx
        js      .uiput
        shl     ax, 1
        rcl     dx, 1
        dec     word [bx+XE]
        jmp     short .uinorm
.uiput: mov     [bx+XS3], dx
        mov     [bx+XS2], ax
        xor     ax, ax
        mov     [bx+XS1], ax
        mov     [bx+XS0], ax
        mov     [bx+XG], ax
        ret

; .xzero: make the X at bx a 0, keeping its sign.
.xzero: xor     ax, ax
        mov     [bx+XG], ax
        mov     [bx+XS0], ax
        mov     [bx+XS1], ax
        mov     [bx+XS2], ax
        mov     [bx+XS3], ax
        mov     [bx+XE], ax
        ret

; The registers.  .tag: the tag of ST(cx), in ax.  .settag: make it
; dx.  .streg: bx = the address of ST(cx).
.tag:   mov     ax, [di+F_SW]
        shr     ax, 11
        add     ax, cx
        and     ax, 7
        shl     ax, 1
        push    cx
        mov     cx, ax
        mov     ax, [di+F_TW]
        shr     ax, cl
        and     ax, 3
        pop     cx
        ret
.settag: push   cx
        push    bx
        mov     ax, [di+F_SW]
        shr     ax, 11
        add     ax, cx
        and     ax, 7
        shl     ax, 1
        mov     cx, ax
        mov     bx, 3
        shl     bx, cl
        not     bx
        and     [di+F_TW], bx
        shl     dx, cl
        or      [di+F_TW], dx
        pop     bx
        pop     cx
        ret
.streg: mov     bx, cx
        shl     bx, 1
        mov     ax, bx
        shl     bx, 2
        add     bx, ax
        lea     bx, [bx+di+F_ST]
        ret

; .getst: ST(cx) into the X at bx: .no if it is empty, or anything but
; 0 or a normal number.
.getst: call    .tag
        cmp     ax, 3
        je      .no6
        push    bx
        call    .streg
        mov     si, bx
        pop     bx
        mov     ax, [si+8]
        mov     dx, ax
        and     dx, 8000h
        mov     [bx+XSN], dx
        and     ax, 7FFFh
        jz      .getz
        cmp     ax, 7FFFh
        je      .no6
        mov     [bx+XE], ax
        mov     ax, [si+6]
        test    ax, 8000h
        jz      .no6
        mov     [bx+XS3], ax
        mov     ax, [si+4]
        mov     [bx+XS2], ax
        mov     ax, [si+2]
        mov     [bx+XS1], ax
        mov     ax, [si]
        mov     [bx+XS0], ax
        mov     word [bx+XG], 0
        ret
.getz:  mov     ax, [si]
        or      ax, [si+2]
        or      ax, [si+4]
        or      ax, [si+6]
        jnz     .no6
        jmp     .xzero
.no6:   jmp     .no

; .putst: ST(cx) = the X at bx, and its tag.
.putst: push    bx
        call    .streg
        mov     si, bx
        pop     bx
        mov     ax, [bx+XE]
        or      ax, ax
        jz      .putz
        or      ax, [bx+XSN]
        mov     [si+8], ax
        mov     ax, [bx+XS3]
        mov     [si+6], ax
        mov     ax, [bx+XS2]
        mov     [si+4], ax
        mov     ax, [bx+XS1]
        mov     [si+2], ax
        mov     ax, [bx+XS0]
        mov     [si], ax
        xor     dx, dx                  ; valid
        jmp     .settag
.putz:  mov     ax, [bx+XSN]
        mov     [si+8], ax
        xor     ax, ax
        mov     [si], ax
        mov     [si+2], ax
        mov     [si+4], ax
        mov     [si+6], ax
        mov     dx, 1                   ; zero
        jmp     .settag

; .push: push the X at bx: .no if ST(7) is not empty, a stack overflow.
; .down turns the stack for a push, .pop pops it, as fpsim.c's turn
; and pop do.
.push:  mov     cx, 7
        call    .tag
        cmp     ax, 3
        jne     .no6
        push    bx
        call    .down
        pop     bx
        xor     cx, cx
        jmp     .putst
.down:  push    es
        push    ds
        pop     es
        push    di
        lea     si, [di+F_ST+68]        ; ST(0) to ST(6) up one
        add     di, F_ST+78
        mov     cx, 35
        std
        rep     movsw
        cld
        pop     di
        pop     es
        mov     ax, [di+F_SW]
        mov     dx, ax
        and     dx, 0C7FFh
        sub     ax, 0800h
        and     ax, 3800h
        or      ax, dx
        mov     [di+F_SW], ax
        ret
.pop:   xor     cx, cx
        mov     dx, 3
        call    .settag
        push    es
        push    ds
        pop     es
        push    word [di+F_ST+8]        ; ST(0), to go round to ST(7)
        push    word [di+F_ST+6]
        push    word [di+F_ST+4]
        push    word [di+F_ST+2]
        push    word [di+F_ST]
        push    di
        lea     si, [di+F_ST+10]        ; ST(1) to ST(7) down one
        add     di, F_ST
        mov     cx, 35
        rep     movsw
        pop     di
        pop     word [di+F_ST+70]
        pop     word [di+F_ST+72]
        pop     word [di+F_ST+74]
        pop     word [di+F_ST+76]
        pop     word [di+F_ST+78]
        pop     es
        mov     ax, [di+F_SW]
        mov     dx, ax
        and     dx, 0C7FFh
        add     ax, 0800h
        and     ax, 3800h
        or      ax, dx
        mov     [di+F_SW], ax
        ret

; .cmp: compare XA with XB and set C3, C2 and C0 as FCOM does.
.cmp:   mov     ax, [bp+XA+XE]
        or      ax, [bp+XB+XE]
        jz      .cmpeq                  ; 0 and 0
        cmp     word [bp+XA+XE], 0
        je      .cmpa0
        cmp     word [bp+XB+XE], 0
        je      .cmpb0
        mov     ax, [bp+XA+XSN]
        cmp     ax, [bp+XB+XSN]
        jne     .cmpb0                  ; by the signs: A's decides
        mov     ax, [bp+XA+XE]          ; by the magnitudes
        cmp     ax, [bp+XB+XE]
        ja      .cmpgt
        jb      .cmplt
        mov     cx, 5
        push    cx
        lea     ax, [bp+XB]
        push    ax
        lea     ax, [bp+XA]
        push    ax
        FCALL   _xcmp
        add     sp, 6
        or      ax, ax
        jz      .cmpeq
        jns     .cmpgt
.cmplt: test    word [bp+XA+XSN], 8000h ; |A| < |B|
        jz      .cmpless
        jmp     short .cmpmore
.cmpgt: test    word [bp+XA+XSN], 8000h ; |A| > |B|
        jnz     .cmpless
        jmp     short .cmpmore
.cmpa0: test    word [bp+XB+XSN], 8000h ; 0 against B
        jz      .cmpless
        jmp     short .cmpmore
.cmpb0: test    word [bp+XA+XSN], 8000h ; A against 0, or signs differ
        jnz     .cmpless
.cmpmore: xor   dx, dx                  ; above: none
        jmp     short .cmpset
.cmpless: mov   dx, 0100h               ; C0
        jmp     short .cmpset
.cmpeq: mov     dx, 4000h               ; C3
.cmpset: mov    ax, [di+F_SW]
        and     ax, 0BAFFh
        or      ax, dx
        mov     [di+F_SW], ax
        ret

; .fist: ST(0) into XA, then .toint.  .toint: XA, a whole number by the
; rounding control, in XP[1..4], with INEX if inexact: .no if the whole
; number is 2^63 or more.  XP[0] is left the fraction.
.fist:  lea     bx, [bp+XA]
        xor     cx, cx
        call    .getst
.toint: mov     ax, [bp+XA+XE]
        or      ax, ax
        jz      .tizero
        cmp     ax, 16383+63
        jae     .no7
        lea     si, [bp+XA+XG]          ; XP[0..4] = XA's significand
        lea     bx, [bp+XP]
        mov     cx, 5
        call    .cpw
        mov     cx, 16383+63
        sub     cx, [bp+XA+XE]
        push    cx
        mov     cx, 5
        push    cx
        lea     ax, [bp+XP]
        push    ax
        FCALL   _xshr
        add     sp, 6
        mov     ax, [bp+XP]             ; the fraction
        mov     dx, ax
        and     dx, 7FFFh               ; below half
        and     ax, 8000h               ; half
        mov     cx, ax
        or      cx, dx
        jz      .tiret
        mov     word [bp+INEX], 1
        call    .rwhich                 ; away from 0?
        jz      .tiret
        add     word [bp+XP+2], 1
        adc     word [bp+XP+4], 0
        adc     word [bp+XP+6], 0
        adc     word [bp+XP+8], 0
.tiret: ret
.tizero: lea    bx, [bp+XP]
        mov     cx, 5
.tiz:   mov     word [bx], 0
        inc     bx
        inc     bx
        loop    .tiz
        ret
.no7:   jmp     .no

; .rwhich: whether a result of sign XA's, with ax its half bit and dx the
; bits below, both not 0 together, is to be rounded away from 0, by the
; rounding control: nz if so.  XP[1] holds the result's last bit for
; .toint; .round passes it in cx instead, by .rwhich2.
.rwhich: mov    cx, [bp+XP+2]
        and     cx, 1
.rwhich2: mov   bx, [di+F_CW]
        and     bx, 0C00h
        jz      .rwnear
        cmp     bx, 0C00h
        je      .rwno                   ; chop
        cmp     bx, 0400h
        je      .rwdown
        test    word [bp+XA+XSN], 8000h ; up: away if positive
        jz      .rwyes
        jmp     short .rwno
.rwdown: test   word [bp+XA+XSN], 8000h ; down: away if negative
        jnz     .rwyes
        jmp     short .rwno
.rwnear: or     ax, ax                  ; nearest: above half, or half
        jz      .rwno                   ; and odd
        or      dx, dx
        jnz     .rwyes
        or      cx, cx
        jnz     .rwyes
.rwno:  xor     ax, ax
        ret
.rwyes: mov     ax, 1
        or      ax, ax
        ret

; .round: round XA to the precision RPC says (0: 24 bits, 2: 53, 3:
; 64) by the rounding control, for exponents EMN to EMX: .no if XA's
; exponent is outside that range, before or after rounding.  Sets INEX
; if inexact.  .rround sets RPC, EMN and EMX for a register.
.rround: mov    ax, [di+F_CW]
        shr     ax, 8
        and     ax, 3
        cmp     ax, 1
        jne     .rrpc
        mov     ax, 3
.rrpc:  mov     [bp+RPC], ax
        mov     word [bp+EMN], 1
        mov     word [bp+EMX], 7FFEh
.round: test    byte [bp+XA+XS3+1], 80h
        jz      .rret                   ; 0
        mov     ax, [bp+XA+XE]
        cmp     ax, [bp+EMN]
        jl      .no7
        cmp     ax, [bp+EMX]
        jg      .no7
        mov     ax, [bp+RPC]
        or      ax, ax
        jz      .r24
        cmp     ax, 2
        je      .r53
        mov     ax, [bp+XA+XG]          ; 64 bits: the guard word goes
        mov     dx, ax
        and     dx, 7FFFh
        and     ax, 8000h
        mov     cx, [bp+XA+XS0]
        and     cx, 1
        mov     word [bp+XA+XG], 0
        mov     bx, 1
        jmp     short .rs0
.r53:   mov     ax, [bp+XA+XS0]         ; 53: 11 bits of s0 too
        mov     dx, ax
        and     dx, 03FFh
        or      dx, [bp+XA+XG]
        mov     cx, ax
        and     cx, 0800h
        and     ax, 0400h
        and     word [bp+XA+XS0], 0F800h
        mov     word [bp+XA+XG], 0
        mov     bx, 0800h
.rs0:   lea     si, [bp+XA+XS0]         ; the word with the last place
        jmp     short .rdo
.r24:   mov     ax, [bp+XA+XS2]         ; 24: the low byte of s2 and below
        mov     dx, ax
        and     dx, 007Fh
        or      dx, [bp+XA+XS1]
        or      dx, [bp+XA+XS0]
        or      dx, [bp+XA+XG]
        mov     cx, ax
        and     cx, 0100h
        and     ax, 0080h
        and     word [bp+XA+XS2], 0FF00h
        xor     bx, bx
        mov     [bp+XA+XS1], bx
        mov     [bp+XA+XS0], bx
        mov     [bp+XA+XG], bx
        mov     bx, 0100h
        lea     si, [bp+XA+XS2]
.rdo:   push    ax                      ; inexact?
        or      ax, dx
        pop     ax
        jz      .rret
        mov     word [bp+INEX], 1
        push    bx
        call    .rwhich2
        pop     bx
        jz      .rret
        add     [si], bx                ; away from 0: one in the last place
        jnc     .rret
        lea     bx, [bp+XA+XS3]
.rcar:  cmp     si, bx
        je      .rover
        inc     si
        inc     si
        add     word [si], 1
        jc      .rcar
        jmp     short .rret
.rover: mov     word [bp+XA+XS3], 8000h ; it carried out of the top
        inc     word [bp+XA+XE]
        mov     ax, [bp+XA+XE]
        cmp     ax, [bp+EMX]
        jg      .no8
.rret:  ret
.no8:   jmp     .no

; .arith: XA = XA op XB, by the reg field as fpsim.c's arith takes it, 1
; multiply, 0 add, 4 XA - XB, 5 XB - XA, 6 XA / XB, 7 XB / XA, rounded
; for a register.
.arith: mov     ax, [bp+REG]
        cmp     ax, 5
        je      .aswap
        cmp     ax, 7
        jne     .anoswap
.aswap: dec     word [bp+REG]           ; the other way round
        call    .swab
.anoswap: mov   ax, [bp+REG]
        cmp     ax, 1
        je      .amul
        cmp     ax, 6
        je      .adiv
        cmp     ax, 4
        jne     .aadd
        xor     word [bp+XB+XSN], 8000h ; XA - XB is XA + -XB
.aadd:  cmp     word [bp+XB+XE], 0
        jne     .aadd1
        cmp     word [bp+XA+XE], 0      ; XA + 0: XA
        jne     .around
        mov     ax, [bp+XA+XSN]         ; 0 + 0: their sign if they agree,
        cmp     ax, [bp+XB+XSN]
        je      .aret
        jmp     .azsign                 ; if not, by the rounding control
.aadd1: cmp     word [bp+XA+XE], 0
        jne     .aadd2
        lea     si, [bp+XB]             ; 0 + XB: XB
        lea     bx, [bp+XA]
        mov     cx, 7
        call    .cpw
        jmp     .around
.aadd2: mov     ax, [bp+XA+XE]          ; the larger first
        cmp     ax, [bp+XB+XE]
        ja      .aord
        jb      .aswp2
        mov     cx, 5
        push    cx
        lea     ax, [bp+XB]
        push    ax
        lea     ax, [bp+XA]
        push    ax
        FCALL   _xcmp
        add     sp, 6
        or      ax, ax
        jns     .aord
.aswp2: call    .swab
.aord:  mov     ax, [bp+XA+XE]          ; line XB up with XA
        sub     ax, [bp+XB+XE]
        jz      .aal
        push    ax
        mov     cx, 5
        push    cx
        lea     ax, [bp+XB]
        push    ax
        FCALL   _xshr
        add     sp, 6
.aal:   mov     cx, 5
        push    cx
        lea     ax, [bp+XB]
        push    ax
        lea     ax, [bp+XA]
        push    ax
        mov     ax, [bp+XA+XSN]
        cmp     ax, [bp+XB+XSN]
        jne     .asub
        FCALL   _xadd
        add     sp, 6
        or      ax, ax
        jz      .around
        mov     ax, 1                   ; it carried: one place right
        push    ax
        mov     cx, 5
        push    cx
        lea     ax, [bp+XA]
        push    ax
        FCALL   _xshr
        add     sp, 6
        or      word [bp+XA+XS3], 8000h
        inc     word [bp+XA+XE]
        jmp     .around
.asub:  FCALL   _xsub
        add     sp, 6
        mov     cx, 5
        push    cx
        lea     ax, [bp+XA]
        push    ax
        FCALL   _xnlz
        add     sp, 4
        cmp     ax, 80
        je      .azero
        or      ax, ax
        jz      .around
        sub     [bp+XA+XE], ax
        push    ax
        mov     cx, 5
        push    cx
        lea     ax, [bp+XA]
        push    ax
        FCALL   _xshl
        add     sp, 6
        jmp     .around
.azero: lea     bx, [bp+XA]             ; x - x: +0, or -0 rounding down
        call    .xzero
.azsign: xor    ax, ax
        mov     dx, [di+F_CW]
        and     dx, 0C00h
        cmp     dx, 0400h
        jne     .azs
        mov     ax, 8000h
.azs:   mov     [bp+XA+XSN], ax
        ret
.amul:  mov     ax, [bp+XB+XSN]         ; the sign
        xor     [bp+XA+XSN], ax
        mov     ax, [bp+XA+XE]
        or      ax, ax
        jz      .aret                   ; 0 times XB
        mov     cx, [bp+XB+XE]
        jcxz    .ato0                   ; XA times 0
        add     ax, cx                  ; the exponent, if in range
        cmp     ax, 16384
        jb      .no9
        sub     ax, 16383
        cmp     ax, 7FFEh
        ja      .no9
        mov     [bp+XA+XE], ax
        lea     ax, [bp+XB]
        push    ax
        lea     ax, [bp+XA]
        push    ax
        lea     ax, [bp+XP]
        push    ax
        FCALL   _xmul
        add     sp, 6
        test    word [bp+XP+18], 8000h
        jz      .amsh
        inc     word [bp+XA+XE]
        jmp     short .amcp
.amsh:  mov     ax, 1
        push    ax
        mov     cx, 10
        push    cx
        lea     ax, [bp+XP]
        push    ax
        FCALL   _xshl
        add     sp, 6
.amcp:  lea     si, [bp+XP+10]          ; XA = the top 5 words
        lea     bx, [bp+XA]
        mov     cx, 5
        call    .cpw
        mov     ax, [bp+XP]             ; and a sticky bit for the rest
        or      ax, [bp+XP+2]
        or      ax, [bp+XP+4]
        or      ax, [bp+XP+6]
        or      ax, [bp+XP+8]
        jz      .around
        or      word [bp+XA+XG], 1
        jmp     short .around
.ato0:  lea     bx, [bp+XA]
        call    .xzero
.aret:  ret
.adiv:  mov     ax, [bp+XB+XSN]         ; the sign
        xor     [bp+XA+XSN], ax
        mov     cx, [bp+XB+XE]
        jcxz    .no9                    ; by 0
        mov     ax, [bp+XA+XE]
        or      ax, ax
        jz      .aret                   ; 0 divided
        add     ax, 16383               ; the exponent, if in range
        cmp     ax, cx
        jbe     .no9
        sub     ax, cx
        cmp     ax, 7FFEh
        ja      .no9
        mov     [bp+XA+XE], ax
        lea     ax, [bp+XB]
        push    ax
        lea     ax, [bp+XA]
        push    ax
        lea     ax, [bp+XP]
        push    ax
        FCALL   _xdiv
        add     sp, 6
        test    word [bp+XP+8], 8000h
        jnz     .adcp
        dec     word [bp+XA+XE]
        mov     ax, 1
        push    ax
        mov     cx, 5
        push    cx
        lea     ax, [bp+XP]
        push    ax
        FCALL   _xshl
        add     sp, 6
.adcp:  lea     si, [bp+XP]
        lea     bx, [bp+XA]
        mov     cx, 5
        call    .cpw
.around: jmp    .rround
.no9:   jmp     .no

; xconst(x, n): copy constant n into x: its 5-word significand and its
; exponent, the first 6 words of a struct xf (fpsim.c).  Each is the
; true value cut to 80 bits, so that it can be rounded once.
ENTRY xconst
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     di, [bp+6]
        mov     si, [bp+8]
        mov     ax, 12
        mul     si
        mov     si, ax
        add     si, consts
        mov     cx, 6
.copy:  mov     ax, [cs:si]
        mov     [di], ax
        inc     si
        inc     si
        inc     di
        inc     di
        loop    .copy
        pop     di
        pop     si
        pop     bp
        retf

consts:                                 ; the order of XC_ in fpsim.c
        dw      0xC4C6, 0xC234, 0x2168, 0xDAA2, 0xC90F, 1       ; pi
        dw      0x492B, 0x8AFE, 0xCD1B, 0x784B, 0xD49A, 1       ; log2(10)
        dw      0xBE87, 0xF0BB, 0x5C17, 0x3B29, 0xB8AA, 0       ; log2(e)
        dw      0x8F89, 0xF798, 0xFBCF, 0x9A84, 0x9A20, -2      ; log10(2)
        dw      0xC9E3, 0x79AB, 0xD1CF, 0x17F7, 0xB172, -1      ; ln(2)
        dw      0x597D, 0x6484, 0xF9DE, 0xF333, 0xB504, 0       ; sqrt(2)
