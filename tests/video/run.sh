#!/bin/sh
# Test the console on each kind of display adapter (cons(4)): IBM's MDA,
# a Hercules card, IBM's CGA, and IBM's EGA with its colour monitor and
# with its monochrome one.  tests/system covers a VGA.
# The machine is the AT clone (CPU=at), because the PS/2's VGA is part
# of the machine, with an ST-506 disk and a serial mouse on COM2.  One
# run boots the system with each adapter (tests/harness/runtest.py,
# VIDEO).
#
# Root logs in on the first, second and fourth screens (Alt-F2,
# Alt-F4), and on each writes a line that only that screen may show.
# The harness saves the screen at every step.  The saved screens must
# show that:
#
#   - the first screen has one login prompt and nothing of the other
#     screens' when the system has started;
#   - the second and fourth screens start with their own login prompt;
#   - each screen shows its own line and no other screen's, and the
#     first screen still does after the other two were shown.
#
# An MDA has memory for one screen, and the console keeps the other
# three screens elsewhere.  A CGA and an EGA have memory for all four
# screens.  86Box's Hercules card has memory for one, as it starts.
#
# Then root fills the second screen with 23 numbered rows, and awk
# writes 4000 numbered lines on the first screen.  While they scroll,
# the harness shows the second screen and the first again, eight times.
# Where the console copies screens, a switch that comes while a screen
# is being drawn has to wait for the drawing.  A scroll that a switch
# cut in two would move some of the second screen's rows up a row.  So
# each time the second screen is shown it must have its 23 rows.  When
# awk is done, the first screen must show awk's last lines in order
# with none missing.
#
# Back on the first screen root starts moused, and the harness moves
# the mouse.  The pointer is one cell in reverse video, on whichever
# screen is shown.  The harness counts the reverse-video cells
# (--cells).  There must be one on the first screen, one on the second,
# and one when the first is shown again.  A screen that was copied with
# the pointer on it would come back with none, or with two.  --cells
# waits for the screen's text to change, which the pointer does not do,
# so a command in the background writes a word there five seconds
# later.
#
# Then the display must go off two seconds after machdep.screen_off is
# set to 2, and come on again when Shift is pressed (--display).  The
# MDA's run leaves this out, because 86Box's MDA draws its picture
# whatever the adapter's mode register says.  The Hercules card's run
# covers it: the console turns both off the same way.
#
# What each screen's tty writes to COM1, and the cell counts, must
# match `expected`.
#
# ADAPTERS in the environment names the adapters to test, if not all
# of them: ADAPTERS="mda cga".  The names are VIDEO's.
#
# TOOLS, TOOLS_KERNEL and TOOLS_PROGRAMS are as in tests/system
# (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/video needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/video
. "$top/tests/harness/system.sh"
buildsys
proto=$top/obj/build/root.proto
if [ "$TOOLS_PROGRAMS" = native ]; then
    proto=$top/obj/nbuild/root.proto
fi

# shows N TEXT, lacks N TEXT: the Nth saved screen has TEXT, or has not.
shows() {
    grep -q -e "$2" screen.$1 && return
    echo "video: with the $video, screen $1 of screen.txt lacks \"$2\"" >&2
    exit 1
}
lacks() {
    grep -q -e "$2" screen.$1 || return 0
    echo "video: with the $video, screen $1 of screen.txt shows \"$2\"" >&2
    exit 1
}

for video in ${ADAPTERS:-mda hercules cga ega ega-mono}; do
    out=$top/obj/tests/video-$video$case
    mkdir -p "$out"
    cd "$out"
    rm -f screen.[0-9]*
    cp "$proto" root.proto
    python3 -I "$top/tools/mkfs.py" -s 24000 root.proto root.fs >/dev/null
    geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 900,15,17 \
        -b "$stand/hdboot.bin" -m "$stand/mbr.bin" video.img \
        a=root.fs b=swap:4000 | tail -1)
    # Text the checks look for is split with quotes where it is typed,
    # so that only the command's output shows it whole.
    # The step after awk's waits for the prompt, not for all-done: the
    # screen scrolls once more after all-done, and a screen saved in the
    # middle of that shows one row twice.
    set -- --hd video.img,$geometry,mfm:9 --mouse serial \
        --key "login: " root \
        --key "# " 'echo "on-scr""een-one"; echo "scr""een `tty`" >/dev/tty00' \
        --key "# " '{Alt-F2}' \
        --key "login: " root \
        --key "# " 'echo "on-scr""een-two"; echo "scr""een `tty`" >/dev/tty00' \
        --key "# " '{Alt-F4}' \
        --key "login: " root \
        --key "# " 'echo "on-scr""een-four"; echo "scr""een `tty`" >/dev/tty00' \
        --key "# " '{Alt-F1}' \
        --key "*on-screen-one" '{Alt-F2}' \
        --key "# " "clear; awk 'BEGIN { for (i = 1; i < 24; i++) print \"row\", i }' </dev/null" \
        --key "# " '{Alt-F1}' \
        --key "*on-screen-one" "clear; awk 'BEGIN { for (i = 0; i < 4000; i++) print \"line\", i }' </dev/null; echo all-do\"\"ne"
    for trip in 1 2 3 4 5 6 7 8; do
        set -- "$@" --key "*line" '{Alt-F2}' --key "# " '{Alt-F1}'
    done
    set -- "$@" \
        --key "# " 'clear; moused tty01; (sleep 5; echo mo""ved) &' \
        --point "# " "-2000,-2000,0,500" \
        --cells "*moved" pointer \
        --key "*moved" '{Alt-F2}' \
        --cells "# " elsewhere \
        --key "# " '{Alt-F1}' \
        --cells "*moved" back \
        --key "*moved" ''
    if [ $video != mda ]; then
        set -- "$@" \
            --key "# " 'sysctl -w machdep.screen_off=2 >/dev/tty00' \
            --display "screen_off: 600 -> 2" 'off {Shift}' \
            --display "" on
    fi
    CPU=at VIDEO=$video TIMEOUT=${TIMEOUT:-600} \
        python3 -I "$top/tests/harness/runtest.py" "$@" \
        --key "# " 'echo "@ex""it 00" >/dev/tty00' \
        --boot video-$video$case

    # The saved screens, each in its own file: screen.1 is the first
    # screen's login prompt, screen.4 the second screen's, screen.6 the
    # second screen with its line, screen.7 the fourth screen's login
    # prompt, screen.9 the fourth screen with its line, and screen.10
    # the first screen when it is shown again.
    awk '/^=+$/ { n++; next } { print > ("screen." (n + 1)) }' screen.txt
    if [ "$(grep -c '^login:' screen.1)" != 1 ]; then
        echo "video: with the $video, the first screen has more than its own login prompt" >&2
        exit 1
    fi
    shows 1 '(console)'
    lacks 1 '(ttyv'
    shows 4 '(ttyv1)'
    lacks 4 '(console)'
    lacks 4 'on-screen-one'
    shows 6 'on-screen-two'
    lacks 6 'on-screen-one'
    shows 7 '(ttyv3)'
    lacks 7 'on-screen-'
    shows 9 'on-screen-four'
    lacks 9 'on-screen-two'
    shows 10 'on-screen-one'
    lacks 10 'on-screen-two'
    lacks 10 'on-screen-four'

    # The saved screens with a numbered row are the second screen: once
    # when its rows were written, once for each of the eight times it
    # was shown while awk wrote on the first screen, and once when it
    # was shown for the pointer.  The saved screens with one of awk's
    # lines are the first screen: all but the last of them while awk was
    # still writing.
    shown=0
    for f in $(grep -l '^row ' screen.[0-9]*); do
        shown=$((shown + 1))
        if ! awk '$1 == "row" { if ($2 != ++n) bad = 1 }
            /^line / { bad = 1 }
            END { exit bad || n != 23 }' $f; then
            echo "video: with the $video, the second screen lost its rows while the first was written (${f#screen.} of screen.txt)" >&2
            exit 1
        fi
    done
    if [ $shown != 10 ]; then
        echo "video: with the $video, the second screen was saved $shown times with its rows, not 10" >&2
        exit 1
    fi
    last=$(grep -l '^all-done' screen.[0-9]* || :)
    if [ $(echo $last | wc -w) -ne 1 ]; then
        echo "video: with the $video, awk was done before the last switch, so the switches did not all come while it wrote" >&2
        exit 1
    fi
    if ! awk '/^all-done/ { done = 1; exit }
        { if ($1 != "line" || NF != 2 || n && $2 != last + 1) bad = 1
          last = $2; n++ }
        END { exit !(done && !bad && n >= 20 && last == 3999) }' $last
    then
        echo "video: with the $video, the first screen does not end with awk's last lines in order (${last#screen.} of screen.txt)" >&2
        exit 1
    fi

    # The getty on COM1 wrote "login: " just before the first line.
    tr -d '\r' < serial.txt | sed 's/^login: //' | grep '^screen ' > got || :
    cat cells.txt >> got
    if ! diff "$here/expected" got; then
        echo "video: with the $video, the results differ from $here/expected" >&2
        exit 1
    fi
done
echo "video: four screens that each keep their own text, the mouse's pointer on the screen it is on, and a display that goes off and comes on: with ${ADAPTERS:-an MDA, a Hercules card, a CGA, and an EGA with a colour and with a monochrome monitor}"
