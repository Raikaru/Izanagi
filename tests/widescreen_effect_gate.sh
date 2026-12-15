#!/bin/sh
# Edge coverage of the full-screen effects widescreen mode carries past the 4:3 canvas (issue #12): the forecast window's
# noise and corner ring, the memory-card screen's circles and the TV-entry tunnel. Real save/walk runs, retained window
# captures (side margins included), statistics from tests/effect_edges.py; no reference image, so it holds on any renderer.
# battle-results and persona-new (the Shuffle Time prompts, the Result and level-up pages, the new-Persona page) also play the same save and walk at 4:3 and compare the part of the wide picture
# at the edge each piece hangs from with that 4:3 frame (tests/effect_edges.py parity).
# parked-walker (Daisuke waiting at the left edge of the same event) is played like blush-glow.
# blush-glow starts the game's own event 850:6 (Ayane at the Okina mall, 07/03; the menu harness's P4PC_START_EVENT) and takes its answer by script: the thin salmon line beside the blush glow must not flash.
# wipe-seam starts the scene-change fade's radial mesh (fade mode 3) in the Dojima street by writing the fade controller (the work block behind the pointer at 0x007642BC: mode, duration,
# counter, state 1 = start) and takes frames of the closed, all-black screen: nothing but black may be in them (no dotted seam of the scene along the mesh's rays).
# analysis starts the battle harness against encounter 101 (three Monopolizing Cupids), lets the driver choose Analysis for the hero (up, up, up, Cross) and takes three frames of the analysis
# cut-in at 4:3 and at the wide aspect: the panel hangs from the left edge as one piece, so the last letter of the long name stands where it does at 4:3 (tests/effect_edges.py).
# analysis and wipe-seam also run with P4PC_GROUP_AUDIT=2 (docs/platform/video_presentation.md "Drawing groups") and tests/group_audit_log.py judges the wide run's log: the groups the scene is
# about must have been drawn (analysis/info, analysis/shade, analysis/diamond and the colour filter's filter/cells; fade/radial), and the audit's violations must be on tests/widescreen_group_open.txt (and nothing on
# it that the run no longer shows: strict by default, P4PC_GROUP_OPEN_STRICT=0 only reports it).
# Usage: widescreen_effect_gate.sh <p4pc> forecast|card-screen|tv-tunnel|battle-frame|calendar|loading|camp-status|camp-slink|title-menu|town-map|dojima-edge|battle-results|persona-new|blush-glow|tv-edge|parked-walker|wipe-seam|analysis 16:9|21:9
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
    battle-results) frames=9244,9522,9524,9530,9660; seed=story0420_5f; walk=save0420_5f_to_training.walk; control=1
        export P4PC_POKE=0x797400=1000@9000 ;; # the protagonist's experience is raised at flip 9000 so that the fight's Result page is followed by his level-up page
    persona-new) frames=10110; seed=story0420_5f; walk=save0420_5f_to_training.walk; control=1
        # the Shuffle Time of pattern 3, variant 1 draws a Persona card; the Persona stock is filled at flip 9790, so the card brings the new-Persona page with the Discard prompt
        case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) pypoke="py -3" ;; *) pypoke=python3 ;; esac
        roster=$(for i in 0 1 2 3 4 5 6 7 8 9 10 11; do printf '0x%x=1048577@9790,' $((0x797F8C + 0x30 * i)); done)
        export P4PC_POKE="$($pypoke "$(dirname "$0")/../tools/shuffle_pokes.py" 3 1),${roster%,}" ;;
    tv-edge) frames=2700; seed=story0421tv; walk=widescreen_tv_entrance.walk ;;
    dojima-edge) frames=949; room=7:1 ;; # a room at its start camera (the menu harness, like fields_gate.sh), no save
    blush-glow) frames=$(seq -s, 1998 2010); room=7:3; event=850:6:0 ;; # the flips of the glow's fade-in, at 30 fps
    parked-walker) frames=$(seq -s, 2056 8 2144); room=7:3; event=850:6:0; export P4PC_EVENT_SHOTS=wide ;; # Daisuke waits at the left edge until about flip 2150
    analysis) frames=5394,5398,5402; battle=101; control=1 ;; # the first analysis of the fight starts at flip 5382 of the driven battle; the panel is complete from flip 5394
    wipe-seam) frames=640,650,660,680; room=7:1
        export P4PC_POKE='*0x007642BC+4=3@600,*0x007642BC+8=20@600,*0x007642BC+12=0@600,*0x007642BC+0=1@600' ;; # the fade closes in about 20 flips from flip 600
    *) echo "widescreen_effect_gate: unknown scene $scene" >&2; exit 2 ;;
esac
case "$scene" in
    analysis|wipe-seam) export P4PC_GROUP_AUDIT=2 ;;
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
if [ -n "${event:-}" ]; then
    # the event's question is answered by the second choice ("Anywhere you want"): wait, then 60 times down + cross, as the dialogue needs
    script=wait200; n=0
    while [ "$n" -lt 60 ]; do script="$script,down,wait5,cross,wait65"; n=$((n + 1)); done
    (cd "$work" && env SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-offscreen}" SDL_AUDIODRIVER=dummy P4PC_TRAP_CONTINUE=1 P4PC_TURBO=2 P4PC_TURBO_WINDOW=4 P4PC_START_MENU="$room" \
        P4PC_START_EVENT="$event" P4PC_AUTOPRESS_LOAD=0 P4PC_AUTOPRESS_FRAMES=1 P4PC_FRAMERATE=30 P4PC_POKE=0x00797b7a:5d0003 P4PC_MENU_SCRIPT="$script" \
        P4PC_NEWGAME_GATE="$((last + 1)),-1:-1" timeout -s KILL 600 "$prog" "$P4PC_ELF" > "$work/boot.log" 2>&1) || { tail -n 20 "$work/boot.log"; exit 1; }
elif [ -n "${battle:-}" ]; then
    run_battle() {
        (cd "$work" && env SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-offscreen}" SDL_AUDIODRIVER=dummy P4PC_TRAP_CONTINUE=1 P4PC_TURBO=2 P4PC_START_BATTLE="$battle" P4PC_BATTLE_DRIVER=up,up,up,cross \
            P4PC_BATTLE_GATE="$((last + 1))" timeout -s KILL 900 "$prog" "$P4PC_ELF" > "$work/boot.log" 2>&1) || { tail -n 20 "$work/boot.log"; exit 1; }
    }
    run_battle
    cp "$work/boot.log" "$work/boot_wide.log"
    if [ -n "${control:-}" ]; then
        P4PC_ASPECT=4:3 P4PC_WINDOW_W=960 P4PC_CAPTURE_PNG="$work/ctl_%d.png" run_battle
    fi
elif [ -n "${room:-}" ]; then
    (cd "$work" && env SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-offscreen}" SDL_AUDIODRIVER=dummy P4PC_TRAP_CONTINUE=1 P4PC_TURBO=2 P4PC_START_MENU="$room" \
        P4PC_NEWGAME_GATE="$((last + 1)),$room" timeout -s KILL 600 "$prog" "$P4PC_ELF" > "$work/boot.log" 2>&1) || { tail -n 20 "$work/boot.log"; exit 1; }
else
    sh "$(dirname "$0")/save_play_gate.sh" "$prog" "$((last + 1))" -1:-1 "$seed" "$walk" || exit "$?"
    if [ -n "${control:-}" ]; then
        # the same walk at 4:3: its frames are the reference for what hangs from each edge
        P4PC_ASPECT=4:3 P4PC_WINDOW_W=960 P4PC_CAPTURE_PNG="$work/ctl_%d.png" sh "$(dirname "$0")/save_play_gate.sh" "$prog" "$((last + 1))" -1:-1 "$seed" "$walk" || exit "$?"
    fi
fi
here=$(cd "$(dirname "$0")" && pwd) || exit 1
wideLog="$work/boot.log"
[ ! -f "$work/boot_wide.log" ] || wideLog="$work/boot_wide.log"
shots=
for n in $(echo "$frames" | tr ',' ' '); do
    shots="$shots $work/frame_$n.png.win.png"
done
if [ -n "${control:-}" ]; then
    shots="$shots --control"
    for n in $(echo "$frames" | tr ',' ' '); do
        shots="$shots $work/ctl_$n.png.win.png"
    done
fi
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        args=
        for shot in $shots; do
            case "$shot" in --control) args="$args --control" ;; *) args="$args $(cygpath -w "$shot")" ;; esac
        done
        # shellcheck disable=SC2086
        py -3 "$(cygpath -w "$here/effect_edges.py")" "$scene" $args ;;
    *)
        # shellcheck disable=SC2086
        python3 "$here/effect_edges.py" "$scene" $shots ;;
esac
edges=$?
audit=0
case "$scene" in
    analysis|wipe-seam)
        case "$scene" in analysis) need="--require analysis/info --require analysis/shade --require analysis/diamond --require filter/cells" ;; *) need="--require fade/radial" ;; esac
        case "$(uname -s)" in
            MINGW*|MSYS*|CYGWIN*) pyaudit="py -3"; log=$(cygpath -w "$wideLog"); script=$(cygpath -w "$here/group_audit_log.py"); open=$(cygpath -w "$here/widescreen_group_open.txt") ;;
            *) pyaudit=python3; log="$wideLog"; script="$here/group_audit_log.py"; open="$here/widescreen_group_open.txt" ;;
        esac
        # shellcheck disable=SC2086
        $pyaudit "$script" "$log" --open "$open" $([ "${P4PC_GROUP_OPEN_STRICT:-1}" != 0 ] && echo --ratchet) $need || audit=$? ;;
esac
[ "$edges" -eq 0 ] && [ "$audit" -eq 0 ]
exit "$?"
