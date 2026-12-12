#!/bin/sh
# The Velvet Room fusion result's glow has no rectangle cut out of it at the top of the picture (public issue 47). The level-99 Apollo save's own fusion
# (tools/systems/apollo_velvet_fusion_glow_gate.txt: Camp > Goho-M > Entrance > Velvet Room > Fuse Personas > Normal Spread > two cards > Yes) plays the result's glow;
# the frames 5640 and 5645 at a 1440x1080 4:3 target are judged by tests/fusion_glow_notch.py: the two bands of the glow mirrored about its centre must agree. The game's
# alpha-0 rectangles (they clear the destination alpha) fail their alpha test and write no Z; as Z-only quads they hid the glow's halo behind a rectangle (3 to 5 levels
# of about 60). No reference image: it holds on any renderer.
#   usage: fusion_glow_notch_gate.sh <p4pc>
# Skips (77) without ISO, ELF or the Apollo save (saves/card_apollo beside the disc).
. "$(dirname "$0")/input_guard.sh"

prog=$1
frames=5640,5645
gate=5646
if [ -z "$P4PC_ISO" ] || [ -z "$P4PC_ELF" ]; then
    echo "fusion_glow_notch_gate: P4PC_ISO or P4PC_ELF unset, skipped"
    exit 77
fi
case $(uname -s) in MINGW*|MSYS*|CYGWIN*) video=windows ;; *) video=offscreen ;; esac
saves=${P4PC_SAVES_DIR:-$(dirname "$P4PC_ELF")/saves}/card_apollo
if [ ! -d "$saves" ]; then
    echo "fusion_glow_notch_gate: no retail save in $saves, skipped"
    exit 77
fi
here=$(cd "$(dirname "$0")" && { pwd -W 2>/dev/null || pwd; })
check_dir=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
. "$(dirname "$0")/artifacts.sh"
gate_artifacts_begin p4pc_fusion_glow_notch || exit 1
run=$work/run
mkdir -p "$run/card/mc0" && cp -r "$saves"/. "$run/card/mc0/" || exit 1
(cd "$run" && env SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-$video}" SDL_AUDIODRIVER=dummy P4PC_CONFIG=none P4PC_TRAP_CONTINUE=1 P4PC_VIRTUAL_CLOCK=1 P4PC_TURBO=2 \
    P4PC_AUTOPRESS_FRAMES=1 P4PC_AUTOPRESS_LOAD=0 P4PC_SAVE_DIR="$run/card" P4PC_WALK_SCRIPT="$here/../tools/systems/apollo_velvet_fusion_glow_gate.txt" \
    P4PC_ASPECT=4:3 P4PC_RESOLUTION=1440x1080 P4PC_HUD_FILTER=sharp P4PC_CAPTURE_FRAMES=$frames P4PC_CAPTURE_PNG="$run/frame_%d.png" \
    P4PC_NEWGAME_GATE="$gate,-1:-1" timeout -s KILL 1500 "$prog" "$P4PC_ELF" > "$run/boot.log" 2>&1)
rc=$?
if [ $rc -ne 0 ]; then
    echo "fusion_glow_notch_gate: p4pc exited $rc"
    tail -n 20 "$run/boot.log"
    exit $rc
fi
args=
for n in $(echo "$frames" | tr ',' ' '); do
    args="$args $run/frame_$n.png"
done
# shellcheck disable=SC2086
python3 "$check_dir/fusion_glow_notch.py" $args
