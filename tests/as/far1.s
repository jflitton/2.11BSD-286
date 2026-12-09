; Two far calls for the linker (usr/src/bin/ld/i286) to make near when
; it can: one to a function of this file, and one to far2.s's.
; tests/as links the two files and looks at the calls.  Nothing here is
; meant to be run.

	bits	16
	cpu	286
	segment	_TEXT public align=2 class=CODE

	extern	_other
	global	_main

	segment	_TEXT
_main:
	call	far _own
	call	far _other
	retf
_own:
	retf
