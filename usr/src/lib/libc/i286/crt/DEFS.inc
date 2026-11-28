; Assembly conventions for the C library and the run-time support routines
; on the 286 (NASM).
;
; Assemble with -DFAR for the medium and large models, where compiled code
; calls every function with a far call.  The macros then follow the model:
;
;       RET     returns as the model's functions do: RETF with -DFAR,
;               RET without
;       CALLC   calls a C function or any other library function: a far
;               call with -DFAR, a near call without
;       RA      is the size of a return address: 4 with -DFAR, 2
;               without.  On entry the first argument is at [SP+RA].
;               After PUSH BP and MOV BP, SP it is at [BP+2+RA].
;
; For the large model, also assemble with -DFARDATA.  In the large model a
; data pointer is far (four bytes), and compiled code keeps nothing in DS.
; Code loads DS with the segment of whatever it points at, as it does ES,
; and a function need not restore DS.  The program's own data, which holds
; the stack, is reached through SS.  So in a file assembled for the large
; model, memory addressed through BX, SI or DI is in the segment last
; loaded into DS.  The stack and the program's variables are reached with
; an SS: prefix or through BP.

        bits    16
        cpu     286

%ifdef FAR
  %define RET   retf
  %define CALLC call far
RA      equ     4
%else
  %define RET   ret
  %define CALLC call
RA      equ     2
%endif

%macro ENTRY 1
        global  %1
%1:
%endmacro

; For a function that takes data pointers, with BP as its frame pointer:
;
;       PTRSIZE is the size of a data pointer: 4 with -DFARDATA, or 2
;       LDSSI n loads the pointer at [BP+n] into DS:SI, and LESDI n
;               loads it into ES:DI.  A far pointer loads its selector
;               too.  For a near pointer, LESDI sets ES to DS for the
;               string instructions.
;       SAVEDS  before LDSSI and RESTDS before the function returns
;               save and restore DS.  Only a far pointer changes DS.
%ifdef FARDATA
PTRSIZE equ     4
  %define SAVEDS push ds
  %define RESTDS pop ds
%macro LDSSI 1
        lds     si, [bp+%1]
%endmacro
%macro LESDI 1
        les     di, [bp+%1]
%endmacro
%else
PTRSIZE equ     2
  %define SAVEDS
  %define RESTDS
%macro LDSSI 1
        mov     si, [bp+%1]
%endmacro
%macro LESDI 1
        mov     di, [bp+%1]
        push    ds
        pop     es
%endmacro
%endif

        segment _TEXT public align=2 class=CODE
