; longest_match (NASM), for gzip, in the large model: deflate.c's
; longest_match in the 286's instructions, used with -DASMV.  It finds
; the same matches, in the same order, as the C, and so gzip writes the
; same bytes.
;
; The compiled C keeps its far pointers into the window in memory and
; loads ES again for every byte it compares.  Here DS holds the window's
; segment and ES the segment of prev while the hash chain is followed,
; and the chain's state is in registers, BP among them.  Most places on
; the chain fail at once, on the two bytes at the end of the best match
; so far or the two at its start.  A place that passes both is compared
; a word at a time with REPE CMPSW, from its fourth byte, with ES set to
; the window too.  (The C does not compare the third byte: it is the
; same when the first two are, since the hash of the three bytes is.)
;
; The offsets are those of deflate_state's members, as deflate.h has
; them, in the large model: a pointer is four bytes, and an unsigned or
; int is two.  Each is used in the compiled C.
;
; deflate.c calls this as uInt longest_match(deflate_state *s,
; IPos cur_match), with a far call.  DS need not be kept in the large
; model, but it is kept, as in the C library's assembly.  The rest of
; what the search keeps is in the program's data, reached through SS.

        bits    16
        cpu     286

W_SIZE          equ     36      ; uInt w_size
W_MASK          equ     40      ; uInt w_mask
WINDOW          equ     42      ; Bytef *window
PREV            equ     50      ; Posf *prev
STRSTART        equ     78      ; uInt strstart
MATCH_START     equ     80      ; uInt match_start
LOOKAHEAD       equ     82      ; uInt lookahead
PREV_LENGTH     equ     84      ; uInt prev_length
MAX_CHAIN       equ     86      ; uInt max_chain_length
GOOD_MATCH      equ     94      ; uInt good_match
NICE_MATCH      equ     96      ; int nice_match

MAX_MATCH       equ     258
MIN_LOOKAHEAD   equ     MAX_MATCH+3+1

S               equ     6       ; the arguments, from BP: s
CUR             equ     10      ; cur_match

        segment match_TEXT public align=2 class=CODE
        segment _DATA public align=2 class=DATA
        segment _BSS public align=2 class=BSS
        group   DGROUP _DATA _BSS

        segment _BSS
limit:  resw    1               ; the place on the chain to stop at
nice:   resw    1               ; nice_match, no more than lookahead
best:   resw    1               ; best_len, the longest match so far
start:  resw    1               ; where it starts
prevlen: resw   1               ; prev_length, the length to beat
scan:   resw    1               ; the string to match, in the window
winoff: resw    1               ; the window's offset
prevseg: resw   1               ; prev's segment

        segment match_TEXT
        global  _longest_match
_longest_match:
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        les     bx, [bp+S]
        mov     si, [es:bx+W_MASK]      ; SI: w_mask
        mov     ax, [es:bx+STRSTART]    ; limit: strstart - MAX_DIST,
        mov     cx, [es:bx+W_SIZE]      ; or 0 if that is less
        sub     cx, MIN_LOOKAHEAD
        sub     ax, cx
        ja      .lim
        xor     ax, ax
.lim:   mov     [ss:limit], ax
        mov     ax, [es:bx+NICE_MATCH]  ; no match beyond the input
        cmp     ax, [es:bx+LOOKAHEAD]
        jbe     .nice
        mov     ax, [es:bx+LOOKAHEAD]
.nice:  mov     [ss:nice], ax
        mov     cx, [es:bx+MAX_CHAIN]   ; CX: how far along the chain
        mov     ax, [es:bx+PREV_LENGTH]
        mov     [ss:best], ax
        mov     [ss:prevlen], ax
        cmp     ax, [es:bx+GOOD_MATCH]  ; a quarter of the chain, if the
        jb      .chain                  ; match is good already
        shr     cx, 2
.chain: mov     ax, [es:bx+PREV+2]
        mov     [ss:prevseg], ax
        mov     ax, [es:bx+WINDOW]
        mov     [ss:winoff], ax
        add     ax, [es:bx+STRSTART]
        mov     [ss:scan], ax
        mov     di, [bp+CUR]            ; DI: cur_match
        mov     bp, [es:bx+PREV]        ; BP: prev's offset
        mov     ds, [es:bx+WINDOW+2]    ; DS: the window
        mov     es, [ss:prevseg]        ; ES: prev
        mov     bx, ax
        mov     dx, [bx]                ; DX: the string's first two bytes
        add     bx, [ss:best]
        mov     ax, [bx-1]              ; AX: its two at best_len - 1
        mov     bx, [ss:winoff]
        add     bx, [ss:best]
        dec     bx                      ; BX: winoff + best_len - 1

; Follow the chain.  A place whose two bytes at best_len - 1 differ from
; the string's cannot give a longer match.

.top:   cmp     ax, [bx+di]
        je      .cand
.next:  and     di, si                  ; cur_match = prev[cur_match & wmask]
        shl     di, 1
        mov     di, [es:bp+di]
        cmp     di, [ss:limit]
        jbe     .done
        loop    .top
        jmp     .done

; Its first two bytes must match too.  Then compare the rest, from the
; fourth byte to one past MAX_MATCH.

.cand:  push    bx
        mov     bx, [ss:winoff]
        cmp     dx, [bx+di]
        jne     .no
        push    cx
        push    si
        push    di
        lea     di, [bx+di+3]
        mov     si, [ss:scan]
        add     si, 3
        mov     cx, ds
        mov     es, cx
        mov     cx, (MAX_MATCH-2)/2
        repe cmpsw
        mov     bx, MAX_MATCH
        je      .len                    ; every byte: MAX_MATCH
        dec     si                      ; back to the word that differs,
        dec     si                      ; and see if its first byte does
        dec     di
        dec     di
        cmpsb
        je      .end
        dec     si
.end:   mov     bx, si
        sub     bx, [ss:scan]           ; BX: the length of this match
.len:   pop     di
        pop     si
        pop     cx
        mov     es, [ss:prevseg]
        cmp     bx, [ss:best]
        jle     .no
        mov     [ss:start], di          ; the longest so far
        mov     [ss:best], bx
        cmp     bx, [ss:nice]
        pop     bx
        jge     .done
        mov     bx, [ss:scan]
        add     bx, [ss:best]
        mov     ax, [bx-1]
        mov     bx, [ss:winoff]
        add     bx, [ss:best]
        dec     bx
        jmp     .next
.no:    pop     bx
        jmp     .next

; match_start is set only if a longer match was found.  The length
; returned is no more than lookahead.

.done:  mov     bp, sp                  ; the frame again, above DS, DI
        add     bp, 6                   ; and SI
        les     bx, [bp+S]
        mov     ax, [ss:best]
        cmp     ax, [ss:prevlen]
        jbe     .same
        mov     cx, [ss:start]
        mov     [es:bx+MATCH_START], cx
.same:  cmp     ax, [es:bx+LOOKAHEAD]
        jbe     .out
        mov     ax, [es:bx+LOOKAHEAD]
.out:   pop     ds
        pop     di
        pop     si
        pop     bp
        retf
