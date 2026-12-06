; fastloop (NASM), for gunzip, in the small model: the loop of zlib's
; inflate_fast (inffast.c), which decodes a block's literals, lengths
; and distances, in the 286's instructions.  fastinf.c calls it.
;
; zlib keeps the input bits not yet used in a 32-bit accumulator and
; shifts it for every code, but the 286 shifts a word at a time, and the
; compiled C shifts a long a bit at a time.  Here the input is a byte
; pointer, SI, and the bit of that byte the next code starts at, BP, 0
; to 7.  A word read at SI and shifted right by BP holds at least 9 bits
; of input: enough for the first table of length codes (zlib's lenbits
; is 9, distbits 6), a second table, or a length's extra bits.  A
; distance's extra bits, up to 13, are taken as 8 and the rest.  Using n
; bits adds n to BP, then moves SI on by BP's whole bytes.
;
; DI is where the output goes, and ES is DS, for STOSB and MOVSB.  A
; match is copied with REP MOVSB, a byte at a time forwards, as zlib's
; loop copies it, so a match that overlaps its own output repeats it.
; Like zlib's, the loop decodes a code at a time while SI is before
; last and DI before end (fastinf.c sets them so that a code cannot
; read past the input or write past the output).
;
; It returns 0 when it stops there, 1 at the end of a block, and 2, 3
; or 4 for zlib's errors: a distance too far back, a bad distance code,
; a bad literal or length code.  It leaves SI, BP and DI in the
; structure.  fastinf.c calls it as int fastloop(struct fast *f).

        bits    16
        cpu     286

F_IN    equ     0               ; struct fast, as fastinf.c has it:
F_OFF   equ     2               ; the byte the next bit is in, and the bit
F_LAST  equ     4
F_OUT   equ     6
F_END   equ     8
F_BEG   equ     10              ; where this call's output starts
F_WEND  equ     12              ; the window's end
F_WHAVE equ     14              ; bytes in the window from before
F_LCODE equ     16
F_DCODE equ     18
F_LMASK equ     20
F_DMASK equ     22

        segment _TEXT public align=2 class=CODE
        segment _DATA public align=2 class=DATA
        segment _BSS public align=2 class=BSS
        group   DGROUP _DATA _BSS

        segment _DATA
masks:  dw      0, 1, 3, 7, 15, 31, 63, 127, 255
        dw      511, 1023, 2047, 4095, 8191, 16383, 32767, 65535

        segment _BSS
fp:     resw    1               ; the structure
last:   resw    1
oend:   resw    1
beg:    resw    1
wend:   resw    1
whave:  resw    1
lcode:  resw    1
dcode:  resw    1
lmask:  resw    1
dmask:  resw    1
len:    resw    1               ; the match's length
dist:   resw    1               ; and its distance

; AX = the next 16 bits from bit BP of [SI], of which 16 - BP are
; input.  CX is lost.
%macro PEEK 0
        mov     ax, [si]
        mov     cx, bp
        shr     ax, cl
%endmacro

; Use AL bits of input.  AX is lost.
%macro USE 0
        xor     ah, ah
        add     ax, bp
        mov     bp, ax
        shr     ax, 3
        add     si, ax
        and     bp, 7
%endmacro

; BX = the entry for the AX bits after a link in the table at T, the
; entry at BX, whose op, in DL, is how many bits.  CX is lost.
%macro LINK 1
        mov     ax, [bx+2]
        push    ax
        mov     bl, dl
        xor     bh, bh
        add     bx, bx
        PEEK
        and     ax, [masks+bx]
        pop     bx
        add     bx, ax
        shl     bx, 1
        shl     bx, 1
        add     bx, [%1]
%endmacro

        segment _TEXT
        global  _fastloop
_fastloop:
        push    bp
        mov     bp, sp
        push    si
        push    di
        mov     bx, [bp+4]
        mov     [fp], bx
        mov     ax, [bx+F_LAST]
        mov     [last], ax
        mov     ax, [bx+F_END]
        mov     [oend], ax
        mov     ax, [bx+F_BEG]
        mov     [beg], ax
        mov     ax, [bx+F_WEND]
        mov     [wend], ax
        mov     ax, [bx+F_WHAVE]
        mov     [whave], ax
        mov     ax, [bx+F_LCODE]
        mov     [lcode], ax
        mov     ax, [bx+F_DCODE]
        mov     [dcode], ax
        mov     ax, [bx+F_LMASK]
        mov     [lmask], ax
        mov     ax, [bx+F_DMASK]
        mov     [dmask], ax
        mov     si, [bx+F_IN]
        mov     di, [bx+F_OUT]
        mov     bp, [bx+F_OFF]
        push    ds
        pop     es
        cld

; A literal, or a length and distance.
top:
        PEEK
        and     ax, [lmask]
        shl     ax, 1
        shl     ax, 1
        mov     bx, ax
        add     bx, [lcode]
dolen:
        mov     dx, [bx]                ; DL the op, DH the bits
        mov     al, dh
        USE
        test    dl, dl
        jnz     notlit
        mov     al, [bx+2]
        stosb
next:
        cmp     si, [last]
        jae     stop
        cmp     di, [oend]
        jb      top
stop:
        xor     ax, ax
done:
        mov     bx, [fp]
        mov     [bx+F_IN], si
        mov     [bx+F_OFF], bp
        mov     [bx+F_OUT], di
        pop     di
        pop     si
        pop     bp
        ret

notlit:
        test    dl, 16
        jz      notlen
        mov     ax, [bx+2]              ; the length's base
        mov     [len], ax
        and     dl, 15                  ; and its extra bits
        jz      dodcode
        mov     bl, dl
        xor     bh, bh
        add     bx, bx
        PEEK
        and     ax, [masks+bx]
        add     [len], ax
        mov     al, dl
        USE
dodcode:
        PEEK
        and     ax, [dmask]
        shl     ax, 1
        shl     ax, 1
        mov     bx, ax
        add     bx, [dcode]
dodist:
        mov     dx, [bx]
        mov     al, dh
        USE
        test    dl, 16
        jz      notdist
        mov     ax, [bx+2]              ; the distance's base
        mov     [dist], ax
        and     dl, 15                  ; and its extra bits
        jz      copy
        cmp     dl, 8
        jbe     .few
        PEEK                            ; 8 of them
        xor     ah, ah
        add     [dist], ax
        inc     si
        sub     dl, 8
        mov     bl, dl
        xor     bh, bh
        add     bx, bx
        PEEK                            ; and the rest, worth 256 each
        and     ax, [masks+bx]
        mov     ah, al
        xor     al, al
        add     [dist], ax
        mov     al, dl
        USE
        jmp     copy
.few:
        mov     bl, dl
        xor     bh, bh
        add     bx, bx
        PEEK
        and     ax, [masks+bx]
        add     [dist], ax
        mov     al, dl
        USE

; Copy the match: from the output before DI, or from the window's end
; and then the output, as zlib does with wnext 0.
copy:
        mov     ax, di
        sub     ax, [beg]               ; the output so far
        mov     dx, [dist]
        mov     cx, [len]
        mov     bx, si
        cmp     dx, ax
        ja      .window
        mov     si, di
        sub     si, dx
        rep movsb
        mov     si, bx
        jmp     next
.window:
        sub     dx, ax                  ; how far into the window
        cmp     dx, [whave]
        ja      .far
        mov     si, [wend]
        sub     si, dx
        cmp     dx, cx
        jae     .rest
        sub     cx, dx                  ; the part from the output
        xchg    cx, dx
        rep movsb
        mov     cx, dx
        mov     si, di
        sub     si, [dist]
.rest:
        rep movsb
        mov     si, bx
        jmp     next
.far:
        mov     si, bx
        mov     ax, 2
        jmp     done

notdist:
        test    dl, 64
        jnz     .bad
        LINK    dcode                   ; a second-level distance code
        jmp     dodist
.bad:
        mov     ax, 3
        jmp     done

notlen:
        test    dl, 64
        jnz     .other
        LINK    lcode                   ; a second-level length code
        jmp     dolen
.other:
        mov     ax, 1                   ; the end of the block
        test    dl, 32
        jnz     done
        mov     ax, 4
        jmp     done
