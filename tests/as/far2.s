; The function that far1.s calls from another file.

	bits	16
	cpu	286
	segment	_TEXT public align=2 class=CODE

	global	_other

	segment	_TEXT
_other:
	retf
