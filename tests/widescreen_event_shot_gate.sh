#!/bin/sh
# Event shots in the wide picture (src/render/p4gl_camera.c, docs/platform/video_presentation.md "Event shots"): the Okina mall event (07/03, event 850:6: Daisuke waits outside the left edge, walking in
# place, until he walks in) is played with the menu harness's P4PC_START_EVENT, the window captures keep the side margins, and tests/event_shot_margins.py judges them with the run's P4PC_EVENT_SHOT_LOG lines:
#   matte  no shot is certified (the default): every shot is matted, the 3D band of both margins is black in every frame (zero motion), the 4:3 centre shows the scene
#   wide   the event is certified (P4PC_EVENT_CERTIFIED=850:6): every shot is wide and the margins show the room
#   cut    the Velvet Room's first event (450:2) with P4PC_EVENT_CERTIFIED_MODE=only and only its shot @41 certified: it alone is wide, and the picture goes back to the matte on exactly the flip of the next cut (flip 623)
#          although the compiled list certifies @80 too: the cut gate does not depend on what is certified
# No reference image: any renderer may judge it.
# Usage: widescreen_event_shot_gate.sh <p4pc> matte|wide|cut 16:9|21:9
. "$(dirname "$0")/input_guard.sh"
prog=$1 mode=$2 aspect=$3
if [ -z "${P4PC_ISO:-}" ] || [ -z "${P4PC_ELF:-}" ]; then
    echo 'widescreen_event_shot_gate: private retail inputs unset, skipped'
    exit 77
fi
case "$aspect" in
    16:9) amode=16:9; width=1280 ;;
    21:9) amode=auto; width=1680 ;;
    *) echo "widescreen_event_shot_gate: unknown aspect $aspect" >&2; exit 2 ;;
esac
event=850:6:0 room=7:3 major=850:6
certified=
case "$mode" in
    matte) frames=$(seq -s, 1000 100 2600) ;;
    wide) frames=$(seq -s, 1000 100 2600); certified=850:6 ;;
    cut) event=450:2:0 major=450:2; frames=$(seq -s, 619 1 627); certified=450:2@41 ;;
    *) echo "widescreen_event_shot_gate: unknown mode $mode" >&2; exit 2 ;;
esac
last=${frames##*,}
here=$(cd "$(dirname "$0")" && pwd) || exit 1
export P4PC_CONFIG=none P4PC_ASPECT="$amode" P4PC_WINDOW_W="$width" P4PC_WINDOW_H=720 P4PC_PRESENT=blit P4PC_RESOLUTION=scale:1
unset P4PC_CAPTURE_STATE P4PC_CAPTURE_REF P4PC_CAPTURE_REF_MAX P4PC_REF_RGB P4PC_REF_MAX P4PC_EVENT_SHOTS P4PC_CUTSCENE_FOV P4PC_EVENT_CERTIFIED_MODE
export P4PC_VIRTUAL_CLOCK=1 P4PC_TURBO_WINDOW=4 P4PC_CAPTURE_FRAMES="$frames" P4PC_CAPTURE_WINDOW=1 P4PC_EVENT_SHOT_LOG=1
if [ -n "$certified" ]; then export P4PC_EVENT_CERTIFIED="$certified"; else unset P4PC_EVENT_CERTIFIED; fi
# the certified list is compiled in and the promotion adds @80 to it: mode only makes the one-shot P4PC_EVENT_CERTIFIED replace it for the cut fixture
if [ "$mode" = cut ]; then export P4PC_EVENT_CERTIFIED_MODE=only; else unset P4PC_EVENT_CERTIFIED_MODE; fi
. "$here/artifacts.sh"
gate_artifacts_begin p4pc_event_shot || exit 1
export P4PC_CAPTURE_PNG="$work/frame_%d.png"
# the event's question is answered by the second choice ("Anywhere you want"): wait, then 60 times down + cross, as the dialogue needs
script=wait200; n=0
while [ "$n" -lt 60 ]; do script="$script,down,wait5,cross,wait65"; n=$((n + 1)); done
(cd "$work" && env SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-offscreen}" SDL_AUDIODRIVER=dummy P4PC_TRAP_CONTINUE=1 P4PC_TURBO=2 P4PC_START_MENU="$room" \
    P4PC_START_EVENT="$event" P4PC_AUTOPRESS_LOAD=0 P4PC_AUTOPRESS_FRAMES=1 P4PC_FRAMERATE=30 P4PC_POKE=0x00797b7a:5d0003 P4PC_MENU_SCRIPT="$script" \
    P4PC_NEWGAME_GATE="$((last + 1)),-1:-1" timeout -s KILL 600 "$prog" "$P4PC_ELF" > "$work/boot.log" 2>&1) || { tail -n 20 "$work/boot.log"; exit 1; }
cutshot=
[ "$mode" = cut ] && cutshot=41
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) native() { cygpath -w "$1"; }; runpy() { py -3 "$@"; } ;;
    *) native() { printf '%s\n' "$1"; }; runpy() { python3 "$@"; } ;;
esac
args=
for n in $(echo "$frames" | tr ',' ' '); do
    case "$mode" in
        cut) args="$args $n:$(native "$work/frame_$n.png.win.png")" ;;
        *) args="$args $(native "$work/frame_$n.png.win.png")" ;;
    esac
done
# shellcheck disable=SC2086
runpy "$(native "$here/event_shot_margins.py")" "$mode" "$(native "$work/boot.log")" "$major" $cutshot $args
exit "$?"
