; Hard disk boot block (NASM, flat binary).
;
; This is the first sector of the system's part of a hard disk, and so the
; first sector of the file system in partition a.  The BIOS loads this
; boot block if the whole disk is the system's.  If the disk is shared,
; the program in the disk's first sector (mbr.s) loads it.  The boot block
; finds the file /boot in that file system, loads it at 0100:0000 and
; starts it there with
;
;       DL      the BIOS's number for the drive
;       SS:SP   a stack at the top of the first 64K
;
; and with interrupts on.  docs/boot.md has the rest.
;
; The boot block first moves itself to 0600, out of the way of what it
; loads.  Only the 446 bytes before the partition table's place are moved,
; and the code must fit in them.  On a disk that is all the system's, the
; table's place must stay empty (docs/disks.md).  In every case the sector
; is the first half of the file system's first block.  The other half is
; the label.
;
; The file system's layout is in sys/h/fs.h, inode.h and dir.h.  /boot
; must be in the root directory, be no more than 56K, and lie within the
; first 1024 cylinders as the BIOS counts them.

        bits    16
        cpu     286

BASE    equ     0x0600          ; where this runs
CODE    equ     446             ; bytes of code
LOAD    equ     0x0100          ; where /boot goes, as a segment

; Variables kept above the code.  A file's first four block addresses
; sit just below its indirect block, which holds the rest.  So the
; address of block N of the file is at ADDR + 4 * N, whichever of the
; two it came from.
nsect   equ     BASE + CODE     ; sectors on a track
nhead   equ     nsect + 2       ; heads
drive   equ     nhead + 2       ; the BIOS's number for the drive
BUF     equ     0x07EC          ; a block: of inodes, or of a directory
SIZE    equ     BUF + 1024      ; the file's size in bytes
ADDR    equ     SIZE + 4        ; its first four block addresses,
IND     equ     ADDR + 16       ;   and its indirect block of 256 more

PCP_2BSD equ    0xB9            ; ../i286at/pcdisk.h
ROOTINO equ     2
INOPB   equ     16              ; inodes in a block

        org     BASE

        cli
        xor     ax, ax
        mov     ss, ax
        mov     sp, ax
        mov     ds, ax
        mov     es, ax
        sti
        cld
        mov     si, 0x7C00
        mov     di, BASE
        mov     cx, CODE / 2
        rep movsw
        jmp     0:go

go:     or      dl, 0x80        ; the PS/2 Model 50's BIOS passes 0
        mov     [drive], dl
        mov     ah, 8           ; get the drive's geometry from the BIOS
        int     0x13
        jc      ioerr
        and     cx, 0x3F
        mov     [nsect], cx
        mov     cl, dh
        inc     cx
        mov     [nhead], cx
        push    ds
        pop     es

; Find the system's part of the disk, the same way the kernel does
; (../i286at/pcdisk.c).  The system's part is the first entry in the
; partition table of the disk's first sector that has the system's type
; number.  If no entry has it, the part is the whole disk.  The entries
; are scanned last to first, so that the first match is the one left in
; start.
        xor     ax, ax
        cwd
        mov     bx, BUF
        call    rdsect
        mov     si, BUF + 446 + 3 * 16
        mov     cx, 4
.part:  cmp     byte [si+4], PCP_2BSD
        jne     .not
        mov     ax, [si+8]
        mov     [start], ax
        mov     ax, [si+10]
        mov     [start+2], ax
.not:   sub     si, 16
        loop    .part

; Look through the root directory for "boot".
        mov     ax, ROOTINO
        call    iget
        xor     cx, cx
.dirblk:
        mov     bx, BUF
        call    fblk
        jnc     nofile
        mov     si, BUF
.entry: cmp     word [si], 0    ; an entry not in use
        je      .next
        cmp     word [si+4], 4  ; the length of its name
        jne     .next
        cmp     word [si+6], 'bo'
        jne     .next
        cmp     word [si+8], 'ot'
        je      .found
.next:  mov     ax, [si+2]      ; the length of the entry
        or      ax, ax
        jz      .dirblk         ; the rest of the block was never used
        add     si, ax
        cmp     si, BUF + 1024
        jb      .entry
        jmp     .dirblk

.found: mov     ax, [si]
        call    iget
        xor     cx, cx
        mov     bx, LOAD << 4
.load:  call    fblk
        jc      .load
        mov     dl, [drive]
        jmp     LOAD:0

nofile: mov     si, nomsg
        jmp     short say
ioerr:  mov     si, iomsg
say:    lodsb
        or      al, al
.stop:  jz      .stop
        mov     ah, 0x0E
        xor     bx, bx
        int     0x10
        jmp     say

; Make inode AX the file being read: load its size, its first four block
; addresses, and its indirect block.  For a file with no indirect block,
; the file system's first block is read in its place.  That does no
; harm, since fblk stops at the file's size.
iget:   add     ax, 2 * INOPB - 1       ; inode 1 is the first of block 2
        mov     si, ax
        shr     ax, 4
        cwd
        mov     bx, BUF
        call    rdblk
        and     si, INOPB - 1
        shl     si, 6
        add     si, BUF + 8     ; the size, then seven addresses
        mov     di, SIZE
        mov     cx, 16
        rep movsw
        mov     ax, [IND]       ; the fifth address is the indirect block's
        mov     dx, [IND+2]
        mov     bx, IND
        jmp     short rdblk

; Read block CX of the file to ES:BX, advance both, and set the carry.
; At the file's end, do nothing and clear the carry.
fblk:   mov     ax, cx
        shl     ax, 10
        cmp     ax, [SIZE]
        jae     .end
        mov     si, cx
        shl     si, 2
        mov     ax, [ADDR+si]
        mov     dx, [ADDR+si+2]
        call    rdblk
        inc     cx
        stc
.end:   ret

; Read block DX:AX of the file system, two sectors, to ES:BX and advance
; BX.
rdblk:  shl     ax, 1
        rcl     dx, 1
        add     ax, [start]
        adc     dx, [start+2]
        call    rdsect
        add     ax, 1
        adc     dx, 0

; Read sector DX:AX of the disk to ES:BX and advance BX.
rdsect: pusha
        xchg    ax, cx          ; divide the top half first, so that
        xchg    ax, dx          ;   neither quotient can be too big
        xor     dx, dx
        div     word [nsect]
        xchg    ax, cx
        div     word [nsect]    ; cx:ax = the track, dx = the sector in it
        inc     dx
        push    dx
        mov     dx, cx
        div     word [nhead]    ; ax = the cylinder, dx = the head
        pop     cx
        cmp     ax, 1023        ; the highest cylinder the BIOS takes
        ja      ioerr
        mov     ch, al
        shl     ah, 6
        or      cl, ah
        mov     dh, dl
        mov     dl, [drive]
        mov     di, 3           ; tries
.try:   mov     ax, 0x0201
        int     0x13
        jnc     .ok
        xor     ax, ax          ; reset the drive
        int     0x13
        dec     di
        jnz     .try
        jmp     ioerr
.ok:    popa
        add     bh, 2
        ret

iomsg:  db      "boot: cannot read the disk", 0
nomsg:  db      "boot: no /boot", 0

start:  dd      0               ; the first sector of the system's part

        times   CODE - ($ - $$) db 0
        times   64 db 0         ; room for a partition table
        dw      0xAA55
