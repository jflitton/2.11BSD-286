#	Makefile	2.3	(2.11BSD) 2025/11/25
#

# 80286: cpp keeps everything in memory (LIBVMF=0), not in a libvmf
# file.  The text of its macros and their names go in segments that
# cpp gets from the system (segalloc(2)).  tcsh's headers and the
# kernel's need that much room.  The rest is in cpp's own data.
LDFLAGS=-i

CFLAGS=-O -DLIBVMF=0 -I.

all : cpp cpp.0

cpp :	cpp.o cpc.o token.o
	$(CC) $(CFLAGS) $(LDFLAGS) -o cpp cpp.o cpc.o token.o

cpp.0 : cpp.1
	/usr/man/manroff cpp.1 > cpp.0

clean :
	rm -f *.o cpp cpp.0

install : cpp cpp.0
	install -s -m 755 -o root -g wheel cpp /lib
	install -m 444 -o root -g staff cpp.0 /usr/man/cat1
