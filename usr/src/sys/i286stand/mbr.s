; The first sector of a hard disk that is shared between systems (NASM,
; flat binary).
;
; The BIOS loads this sector and starts it.  This code loads the first
; sector of the partition that the partition table marks active, and starts
; that sector as the BIOS would have, with:
;
;       DL      the BIOS's number for the drive
;       DS:SI   the partition's entry in the table
;
; Every PC system expects this of the disk's first sector.  So this code
; starts another system's partition as well as this system's (hdboot.s),
; and another system's first sector will start this system's partition.
; The table itself is not in this file.  tools/mkdisk.py puts this code
; before the table it writes.  Anything else that installs this code
; must leave bytes 446 to 509 alone.

        bits    16
        cpu     286

BASE    equ     0x0600          ; where this runs
TABLE   equ     BASE + 446

        org     BASE

        cli
        xor     ax, ax
        mov     ss, ax
        mov     sp, 0x7C00
        mov     ds, ax
        mov     es, ax
        sti
        cld
        mov     si, 0x7C00
        mov     di, BASE
        mov     cx, 256
        rep movsw
        jmp     0:go

; The BIOS passes the drive's number in DL, but the PS/2 Model 50's
; passes 0.  Every hard disk's number has the high bit set, so set it.
go:     or      dl, 0x80
        mov     si, TABLE
        mov     cx, 4
.part:  cmp     byte [si], 0x80
        je      .boot
        add     si, 16
        loop    .part
        mov     si, nomsg
        jmp     short say

.boot:  mov     di, 3           ; tries
.try:   mov     dh, [si+1]      ; its first sector: head,
        mov     cx, [si+2]      ;   sector and cylinder
        mov     bx, 0x7C00
        mov     ax, 0x0201
        int     0x13
        jnc     .ok
        xor     ax, ax          ; reset the drive
        int     0x13
        dec     di
        jnz     .try
        mov     si, iomsg
        jmp     short say
.ok:    cmp     word [0x7DFE], 0xAA55
        jne     .none
        jmp     0:0x7C00
.none:  mov     si, bootmsg

say:    lodsb
        or      al, al
.stop:  jz      .stop
        mov     ah, 0x0E
        xor     bx, bx
        int     0x10
        jmp     say

nomsg:  db      "No part of this disk is marked to boot", 0
iomsg:  db      "Cannot read the disk", 0
bootmsg: db     "Nothing to boot in the part marked", 0

        times   446 - ($ - $$) db 0
        times   64 db 0         ; the table
        dw      0xAA55
