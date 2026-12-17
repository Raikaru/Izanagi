#!/bin/sh
# The HUD filter's sharp mode on the Velvet Room's fusion result (public issue 38): the level-99 Apollo save's own fusion (tools/systems/apollo_velvet_fusion_glow_gate.txt:
# Camp > Goho-M > Entrance > Velvet Room > Fuse Personas > Normal Spread > two cards > Yes) plays the result's glow, a 32x32 gradient sprite stretched over some 1700 canvas units.
# The walk runs twice at a 1440x1080 target, once with video.hud_filter pixel and once with sharp, and the glow frames (the white ball, no interface text over them) are
# compared by tests/hud_filter_glow.py: sharp bilinear made the glow a grid of 54-unit blocks (mean difference 3.6, 14 % of the pixels over 8 levels); with the blend widening
# on a magnified texture the frames are the pixel mode's up to sampling (mean 0.1, none over 8). No reference image: it holds on any renderer.
#   usage: hud_filter_fusion_gate.sh <p4pc>
# Skips (77) without ISO, ELF or the Apollo save (saves/card_apollo beside the disc).
. "$(dirname "$0")/input_guard.sh"

prog=$1
frames=5330,5345,5360
gate=5361
if [ -z "$P4PC_ISO" ] || [ -z "$P4PC_ELF" ]; then
    echo "hud_filter_fusion_gate: P4PC_ISO or P4PC_ELF unset, skipped"
    exit 77
fi
case $(uname -s) in MINGW*|MSYS*|CYGWIN*) video=windows ;; *) video=offscreen ;; esac
saves=${P4PC_SAVES_DIR:-$(dirname "$P4PC_ELF")/saves}/card_apollo
if [ ! -d "$saves" ]; then
    echo "hud_filter_fusion_gate: no retail save in $saves, skipped"
    exit 77
fi
here=$(cd "$(dirname "$0")" && { pwd -W 2>/dev/null || pwd; })
check_dir=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
. "$(dirname "$0")/artifacts.sh"
gate_artifacts_begin p4pc_hud_filter_fusion || exit 1
base=$work
for mode in pixel sharp; do
    run=$base/$mode
    mkdir -p "$run/card/mc0" && cp -r "$saves"/. "$run/card/mc0/" || exit 1
    (cd "$run" && env SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-$video}" SDL_AUDIODRIVER=dummy P4PC_CONFIG=none P4PC_TRAP_CONTINUE=1 P4PC_VIRTUAL_CLOCK=1 P4PC_TURBO=2 \
        P4PC_AUTOPRESS_FRAMES=1 P4PC_AUTOPRESS_LOAD=0 P4PC_SAVE_DIR="$run/card" P4PC_WALK_SCRIPT="$here/../tools/systems/apollo_velvet_fusion_glow_gate.txt" \
        P4PC_ASPECT=4:3 P4PC_RESOLUTION=1440x1080 P4PC_HUD_FILTER=$mode P4PC_CAPTURE_FRAMES=$frames P4PC_CAPTURE_PNG="$run/frame_%d.png" \
        P4PC_NEWGAME_GATE="$gate,-1:-1" timeout -s KILL 1500 "$prog" "$P4PC_ELF" > "$run/boot.log" 2>&1)
    rc=$?
    if [ $rc -ne 0 ]; then
        echo "hud_filter_fusion_gate: $mode: p4pc exited $rc"
        tail -n 20 "$run/boot.log"
        exit $rc
    fi
done
args=
for n in $(echo "$frames" | tr ',' ' '); do
    args="$args $base/pixel/frame_$n.png $base/sharp/frame_$n.png"
done
# shellcheck disable=SC2086
python3 "$check_dir/hud_filter_glow.py" $args
