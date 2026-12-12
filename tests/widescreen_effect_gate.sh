#!/bin/sh
# Edge coverage of the full-screen effects widescreen mode carries past the 4:3 canvas (issue #12): the forecast window's
# noise and corner ring, the memory-card screen's circles and the TV-entry tunnel. Real save/walk runs, retained window
# captures (side margins included), statistics from tests/effect_edges.py; no reference image, so it holds on any renderer.
# Usage: widescreen_effect_gate.sh <p4pc> forecast|card-screen|tv-tunnel|battle-frame|calendar|loading|camp-status|camp-slink|title-menu|town-map|dojima-edge 16:9|21:9
. "$(dirname "$0")/input_guard.sh"
prog=$1 scene=$2 aspect=$3
if [ -z "${P4PC_ISO:-}" ] || [ -z "${P4PC_ELF:-}" ]; then
    echo 'widescreen_effect_gate: private retail inputs unset, skipped'
    exit 77
fi
case "$scene" in
    forecast) frames=2200; seed=story0415; walk=widescreen_forecast.walk ;;
    card-screen) frames=2800,2900,3000,3700,3900; seed=story0415; walk=widescreen_card_screen.walk ;;
    tv-tunnel) frames=$(seq -s, 2926 2985); seed=story0421; walk=school_to_tv.walk ;;
    battle-frame) frames=6060,6100; seed=story0523tv; walk=save0523tv_to_bathhouse_5f.walk ;;
    calendar) frames=1612,1620,1644; seed=story0417; walk=repro_0417_night.walk ;;
    loading) frames=100,110,120,130,140,150; seed=story0415; walk=widescreen_loading.walk ;;
    camp-status) frames=1780,1800,1840; seed=story0415; walk=widescreen_camp_status.walk ;;
    camp-slink) frames=1820,1940,2120; seed=playthrough1120evening; walk=widescreen_camp_slink.walk ;;
    title-menu) frames=770,780,790,800; seed=story0415; walk=widescreen_loading.walk ;;
    town-map) frames=2100,2180,2260; seed=story0418; walk=widescreen_town_map.walk ;;
    dojima-edge) frames=949; room=7:1 ;; # a room at its start camera (the menu harness, like fields_gate.sh), no save
    *) echo "widescreen_effect_gate: unknown scene $scene" >&2; exit 2 ;;
esac
case "$aspect" in
    16:9) mode=16:9; width=1280 ;;
    21:9) mode=auto; width=1680 ;;
    *) echo "widescreen_effect_gate: unknown aspect $aspect" >&2; exit 2 ;;
esac
last=${frames##*,}
export P4PC_CONFIG=none P4PC_ASPECT="$mode" P4PC_WINDOW_W="$width" P4PC_WINDOW_H=720 P4PC_PRESENT=blit
export P4PC_RESOLUTION=scale:1
unset P4PC_CAPTURE_STATE P4PC_CAPTURE_REF P4PC_CAPTURE_REF_MAX P4PC_REF_RGB P4PC_REF_MAX
export P4PC_VIRTUAL_CLOCK=1 P4PC_TURBO_WINDOW=1 P4PC_CAPTURE_FRAMES="$frames" P4PC_CAPTURE_WINDOW=1
. "$(dirname "$0")/artifacts.sh"
gate_artifacts_begin p4pc_effects || exit 1
export P4PC_CAPTURE_PNG="$work/frame_%d.png"
if [ -n "${room:-}" ]; then
    (cd "$work" && env SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-offscreen}" SDL_AUDIODRIVER=dummy P4PC_TRAP_CONTINUE=1 P4PC_TURBO=2 P4PC_START_MENU="$room" \
        P4PC_NEWGAME_GATE="$((last + 1)),$room" timeout -s KILL 600 "$prog" "$P4PC_ELF" > "$work/boot.log" 2>&1) || { tail -n 20 "$work/boot.log"; exit 1; }
else
    sh "$(dirname "$0")/save_play_gate.sh" "$prog" "$((last + 1))" -1:-1 "$seed" "$walk" || exit "$?"
fi
here=$(cd "$(dirname "$0")" && pwd) || exit 1
shots=
for n in $(echo "$frames" | tr ',' ' '); do
    shots="$shots $work/frame_$n.png.win.png"
done
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        args=
        for shot in $shots; do args="$args $(cygpath -w "$shot")"; done
        # shellcheck disable=SC2086
        py -3 "$(cygpath -w "$here/effect_edges.py")" "$scene" $args ;;
    *)
        # shellcheck disable=SC2086
        python3 "$here/effect_edges.py" "$scene" $shots ;;
esac
exit "$?"
