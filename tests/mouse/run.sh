#!/bin/sh
# Test the mouse: the PS/2 mouse's driver, psm(4), and a serial mouse,
# each read by moused(8), which shows a pointer on the console and
# copies and pastes with it (cons(4)).  The machine has 86Box's PS/2
# mouse in one run and its Microsoft serial mouse on COM2 in the other
# (tests/harness/runtest.py --mouse).  In the PS/2 run, /etc/rc starts
# moused by itself, because rc.conf names no mouse, and root checks that
# moused is running.  In the serial run, root starts moused.  Root logs
# in on the screen.  The harness then moves and clicks the mouse
# (--point).  The pointer goes to the top left corner, where it stops
# however far the mouse moves, and there the mouse:
#
#   - copies a line with three clicks, and pastes it with the right
#     button at the prompt, where the pasted line runs;
#   - copies a word with two clicks, and pastes it as the answer to
#     sh's read;
#   - drags along the first row, which copies the row without its
#     trailing blanks, and pastes the row as the answer to read;
#   - clicks while a program has asked for xterm's mouse reports
#     (mode 1000), so the program reads the click instead.
#
# The harness counts the reverse-video cells on the screen (--cells).
# There must be none once moused has started, because the pointer shows
# only after the mouse moves; one, the pointer, after the line is
# pasted, because the pasted line's echo ends the selection; and none
# once Return is typed, because typing hides the pointer.
#
# The commands write their results to COM1, where the harness reads
# them.  Those results and the cell counts must match `expected`.  The
# PS/2 run also needs the kernel's "psm0 irq 12".
#
# TOOLS, TOOLS_KERNEL and TOOLS_PROGRAMS are as in tests/system
# (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/mouse needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/mouse
. "$top/tests/harness/system.sh"
buildsys
proto=$top/obj/build/root.proto
if [ "$TOOLS_PROGRAMS" = native ]; then
    proto=$top/obj/nbuild/root.proto
fi

# To the corner, then three clicks; two clicks; a drag; one click.  The
# right button pastes.
corner=-2000,-2000,0,500
line="$corner 0,0,1 0,0,0 0,0,1 0,0,0 0,0,1 0,0,0 0,0,2 0,0,0"
word="$corner 0,0,1 0,0,0 0,0,1 0,0,0 0,0,2 0,0,0"
drag="$corner 0,0,1 2000,0,1,500 0,0,0 0,0,2 0,0,0"
click="$corner 0,0,1 0,0,0"

for mouse in ps2 serial; do
    case $mouse in
    ps2) start="ps ax | grep '[m]oused psm0' >/dev/null" ;;
    serial) start="moused tty01" ;;
    esac
    out=$top/obj/tests/mouse-$mouse$case
    mkdir -p "$out"
    cd "$out"
    cp "$proto" root.proto
    python3 -I "$top/tools/mkfs.py" -s 24000 root.proto root.fs >/dev/null
    geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
        -b "$stand/hdboot.bin" -m "$stand/mbr.bin" mouse.img \
        a=root.fs b=swap:4000 | tail -1)
    # Text the steps wait for is split with quotes where it is typed,
    # so that only the program's output shows it whole.
    TIMEOUT=${TIMEOUT:-600} python3 -I "$top/tests/harness/runtest.py" \
        --hd mouse.img,$geometry,xtide --mouse $mouse \
        --key "login: " root \
        --key "# " "$start; echo moused-st\"\"arted \$? >/dev/tty00" \
        --cells "# " start \
        --key "# " "clear; echo echo line-pas\"\"ted '>/dev/tty00'" \
        --point "# " "$line" \
        --cells "# echo line-pasted >/dev/tty00" moved \
        --key "# echo line-pasted >/dev/tty00" "" \
        --cells "# " typed \
        --key "# " "clear; echo word\"\"x-y.z tail; read w; echo \"got \$w\" >/dev/tty00" \
        --point "*wordx-y.z tail" "$word" \
        --key "*wordx-y.z" "" \
        --key "# " "clear; echo dra\"\"g-me-please; read w; echo \"dragged \$w\" >/dev/tty00" \
        --point "*drag-me-please" "$drag" \
        --key "*drag-me-please" "" \
        --key "# " "stty raw -echo; printf '\\033[?1000h'; echo rea\"\"dy; dd bs=1 count=12 2>/dev/null | od -b >/dev/tty00; printf '\\033[?1000l'; stty -raw echo" \
        --point "*ready" "$click" \
        --key "# " 'echo "@ex""it 00" >/dev/tty00' \
        --boot mouse-$mouse$case

    # The getty on COM1 wrote "login: " just before the first result
    # line, so it is removed from the start of that line.
    tr -d '\r' < serial.txt | tr -s ' ' | sed 's/^login: //' |
        grep -e '^moused-started' -e '^line-pasted' -e '^got ' \
            -e '^dragged ' -e '^0000000 ' > got || :
    cat cells.txt >> got
    if ! diff "$here/expected" got; then
        echo "mouse: with the $mouse mouse, the results differ from $here/expected" >&2
        exit 1
    fi
    if [ $mouse = ps2 ] && ! tr -d '\r' < serial.txt | grep -q '^psm0 irq 12$'; then
        echo "mouse: the kernel did not find the PS/2 mouse" >&2
        exit 1
    fi
done
echo "mouse: copied and pasted a line, a word and a drag, reported a click, and hid the pointer until a move and on typing, with a PS/2 and a serial mouse"
