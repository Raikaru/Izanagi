#!/bin/sh
# The rainy morning's walk to school at a wide aspect (public issue 42, "almost the entire infinite location disappeared" in 0.1.8.4): the road with its fence, bushes and trees is
# made of animated field models that a wide event camera sees outside the 4:3 view all the time, and the hide of a character parked at the picture's edge (public issue 44) took
# them for waiting characters. The gate plays the 04/28 walk (save story0427rescued: Yu and Chie on the road) twice, as it is and with P4PC_PARK=0 (no character is parked), at 30 or
# 60 fps, and requires the same pictures from both (tests/school_route_edges.py): the hide may only ever touch a character.
# Usage: widescreen_school_route_gate.sh <p4pc> 30|60 16:9|21:9
. "$(dirname "$0")/input_guard.sh"
prog=$1 rate=$2 aspect=$3
if [ -z "${P4PC_ISO:-}" ] || [ -z "${P4PC_ELF:-}" ]; then
    echo 'widescreen_school_route_gate: private retail inputs unset, skipped'
    exit 77
fi
seed=story0427rescued
case "$rate" in
    30) frames=4000,4060,4120,4180,4240,4300; walk=school_sleep_to_school.walk ;;      # the road, then Chie and Yu walking along it
    60) frames=6750,6820,6890,6960,7030,7100; walk=widescreen_school_route_60.walk    # the same walk with its waits doubled
        export P4PC_FRAMERATE=60 ;;
    *) echo "widescreen_school_route_gate: unknown rate $rate" >&2; exit 2 ;;
esac
case "$aspect" in
    16:9) mode=16:9; width=1280 ;;
    21:9) mode=auto; width=1680 ;;
    *) echo "widescreen_school_route_gate: unknown aspect $aspect" >&2; exit 2 ;;
esac
last=${frames##*,}
export P4PC_CONFIG=none P4PC_ASPECT="$mode" P4PC_WINDOW_W="$width" P4PC_WINDOW_H=720 P4PC_PRESENT=blit
export P4PC_RESOLUTION=scale:1
unset P4PC_CAPTURE_STATE P4PC_CAPTURE_REF P4PC_CAPTURE_REF_MAX P4PC_REF_RGB P4PC_REF_MAX
export P4PC_VIRTUAL_CLOCK=1 P4PC_TURBO_WINDOW=1 P4PC_CAPTURE_FRAMES="$frames" P4PC_CAPTURE_WINDOW=1
. "$(dirname "$0")/artifacts.sh"
gate_artifacts_begin p4pc_school_route || exit 1
here=$(cd "$(dirname "$0")" && pwd) || exit 1
P4PC_CAPTURE_PNG="$work/frame_%d.png" sh "$here/save_play_gate.sh" "$prog" "$((last + 1))" -1:-1 "$seed" "$walk" || exit "$?"
P4PC_PARK=0 P4PC_CAPTURE_PNG="$work/ctl_%d.png" sh "$here/save_play_gate.sh" "$prog" "$((last + 1))" -1:-1 "$seed" "$walk" || exit "$?"
shots=
ctl=
for n in $(echo "$frames" | tr ',' ' '); do
    shots="$shots $work/frame_$n.png.win.png"
    ctl="$ctl $work/ctl_$n.png.win.png"
done
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        args=
        for shot in $shots; do args="$args $(cygpath -w "$shot")"; done
        args="$args --control"
        for shot in $ctl; do args="$args $(cygpath -w "$shot")"; done
        # shellcheck disable=SC2086
        py -3 "$(cygpath -w "$here/school_route_edges.py")" $args ;;
    *)
        # shellcheck disable=SC2086
        python3 "$here/school_route_edges.py" $shots --control $ctl ;;
esac
exit "$?"
