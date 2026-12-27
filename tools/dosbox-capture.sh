#!/bin/sh
# Records a DOS game's AdLib output as a DOSBox raw OPL capture (.dro), with no one at the
# keyboard: DOSBox-X runs on a private Xvfb display, xdotool starts and stops the capture
# from DOSBox-X's own Capture menu, and timed key presses can drive the game to the music wanted.
#
#   tools/dosbox-capture.sh [options] GAME_DIR COMMAND OUT.dro
#
#   -t SECONDS   how long to record (default 60)
#   -w SECONDS   wait after starting DOSBox-X before recording (default 2)
#   -k AT:KEYS   at AT seconds after DOSBox-X starts, press KEYS (xdotool key names,
#                space-separated: Return Escape space a 1 F1 Down ...); repeatable,
#                e.g. -k "40:x Return" -k "55:Down Down Return"
#   -c LINE      an extra DOSBox-X config line as section.key=value (repeatable),
#                e.g. -c cpu.cycles="fixed 30000"
#   -s SECONDS   take a screenshot (OUT-N.png) every SECONDS, to see where the game got to
#   -x           use the current display instead of Xvfb, to watch
#
# The game directory is copied to a temporary directory first, so the game never writes
# saves or configuration into the original. The capture starts at the first note played.
set -eu

seconds=60 lead=2 keys= shots=0 visible=0 extra=
while getopts t:w:k:c:s:x opt; do
	case $opt in
	t) seconds=$OPTARG ;;
	w) lead=$OPTARG ;;
	k) keys="$keys$OPTARG
" ;;
	c) extra="$extra$OPTARG
" ;;
	s) shots=$OPTARG ;;
	x) visible=1 ;;
	*) sed -n '2,20s/^# \{0,1\}//p' "$0" >&2; exit 2 ;;
	esac
done
shift $((OPTIND - 1))
if [ $# -ne 3 ]; then
	sed -n '2,20s/^# \{0,1\}//p' "$0" >&2
	exit 2
fi
game=$1 command=$2 out=$3
for tool in dosbox-x xdotool; do
	command -v $tool >/dev/null || { echo "$0: needs $tool" >&2; exit 1; }
done
[ $visible = 1 ] || command -v Xvfb >/dev/null || { echo "$0: needs Xvfb (or -x)" >&2; exit 1; }
[ -d "$game" ] || { echo "$0: $game is not a directory" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/dosbox-capture.XXXXXX")
xvfb= dosbox=
cleanup() {
	[ -z "$dosbox" ] || kill "$dosbox" 2>/dev/null || true
	[ -z "$xvfb" ] || kill "$xvfb" 2>/dev/null || true
	rm -rf -- "$work"
}
trap cleanup EXIT INT TERM

cp -a -- "$game" "$work/c"
mkdir "$work/captures"

# Extra lines go into their sections; DOSBox-X accepts a section more than once.
extra_conf=$(printf '%s' "$extra" | while IFS= read -r line; do
	[ -n "$line" ] || continue
	section=${line%%.*} rest=${line#*.}
	printf '[%s]\n%s\n' "$section" "$rest"
done)

cat > "$work/capture.conf" <<EOF
[sdl]
output=surface
showmenu=true
[dosbox]
machine=svga_s3
memsize=16
captures=$work/captures
[cpu]
core=normal
cycles=fixed 20000
[sblaster]
sbtype=sb16
oplmode=opl2
oplemu=nuked
[speaker]
pcspeaker=false
$extra_conf
[autoexec]
mount c "$work/c"
c:
EOF
echo "$command" >> "$work/capture.conf"

if [ $visible = 1 ]; then
	display=${DISPLAY:?no DISPLAY for -x}
else
	n=90
	while [ -e /tmp/.X$n-lock ]; do n=$((n + 1)); done
	display=:$n
	Xvfb $display -screen 0 1024x768x24 >/dev/null 2>&1 &
	xvfb=$!
	sleep 1
fi

DISPLAY=$display SDL_AUDIODRIVER=dummy dosbox-x -defaultconf -conf "$work/capture.conf" \
	> "$work/dosbox.log" 2>&1 &
dosbox=$!

# Capture > Record FM (OPL) output, a toggle. The window sits at the top left of a display
# with no window manager; under -x the menu is found from the window's position.
toggle() {
	set -- $(DISPLAY=$display xdotool search --pid $dosbox 2>/dev/null | head -1)
	x=0 y=0
	if [ $visible = 1 ] && [ $# -gt 0 ]; then
		eval "$(DISPLAY=$display xdotool getwindowgeometry --shell "$1")"
		x=$X y=$Y
	fi
	DISPLAY=$display xdotool mousemove $((x + 331)) $((y + 7)) click 1 sleep 0.5 \
		mousemove $((x + 391)) $((y + 129)) click 1 mousemove $((x + 600)) $((y + 700))
}

shot() {
	if command -v import >/dev/null; then
		DISPLAY=$display import -window root "${out%.dro}-$1.png" 2>/dev/null || true
	fi
}

window() {
	DISPLAY=$display xdotool search --pid $dosbox 2>/dev/null | head -1
}

# Presses the keys due at this second.
press() {
	printf '%s' "$keys" | while IFS= read -r event; do
		[ -n "$event" ] && [ "${event%%:*}" -eq "$1" ] || continue
		# SDL ignores synthetic events sent to a window: focus it and press real keys
		DISPLAY=$display xdotool windowfocus "$(window)" 2>/dev/null || true
		for key in ${event#*:}; do
			DISPLAY=$display xdotool keydown "$key" sleep 0.15 keyup "$key"
			sleep 0.3
		done
	done
}

# One loop a second: the recording runs from $lead to $lead + $seconds.
t=0 n=0 recording=0
while [ $t -lt $((lead + seconds)) ]; do
	if [ $t -eq "$lead" ]; then
		toggle
		recording=1
	fi
	press $t
	sleep 1
	t=$((t + 1))
	if ! kill -0 $dosbox 2>/dev/null; then
		echo "$0: DOSBox-X stopped after ${t}s" >&2
		break
	fi
	if [ "$shots" -gt 0 ] && [ $((t % shots)) -eq 0 ]; then
		n=$((n + 1))
		shot $n
	fi
done
[ $recording = 0 ] || ! kill -0 $dosbox 2>/dev/null || toggle
sleep 1

set -- "$work"/captures/*.dro
if [ ! -e "$1" ]; then
	echo "$0: no capture was written; DOSBox-X said:" >&2
	grep -i -e opl -e capture "$work/dosbox.log" >&2 || true
	exit 1
fi
cp -- "$1" "$out"
echo "$out"
