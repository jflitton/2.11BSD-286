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

        segment _TEXT public align=2 class=CODE
