#!/bin/sh
# F12 in the running game (docs/platform/diagnostics.md, "F12: one-key report"): the settings harness presses F12 on a field, the game writes the report zip
# into <profile>/crash-reports, shows the notice (a picture of it is kept) and a second F12 while the notice is up asks for the folder to be opened.
# The zip is then checked: report.txt, the current log, the picture as a real PNG, mods.txt, the settings, and no save or disc path.
. "$(dirname "$0")/input_guard.sh"
if [ -z "${P4PC_ISO:-}" ] || [ -z "${P4PC_ELF:-}" ]; then
  echo "f12_report: private disc/ELF unset, skipped"
  exit 77
fi
prog=$1
py=${2:-python3}
here=$(dirname "$0")
. "$here/artifacts.sh"
gate_artifacts_begin p4pc_f12_report || exit 1
wwork=$(cygpath -m "$work" 2>/dev/null || echo "$work")
mkdir -p "$work/profile" "$work/card"
script='wait120,shot:before,settings-key:F12,wait90,shot:f12_notice,wait200,shot:f12_notice_later,wait30,settings-check:f12-report'
(cd "$work" && env SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-offscreen}" SDL_AUDIODRIVER=dummy \
  P4PC_HIDDEN_WINDOW=1 P4PC_INPUT=script P4PC_CONFIG=none P4PC_SAVE_DIR="$wwork/card" \
  P4PC_PRESENT=blit P4PC_SETTINGS_TEST=1 P4PC_F12_TEST="$wwork/profile" P4PC_START_MENU=7:2 P4PC_MENU_EXIT=1 \
  P4PC_MENU_STEP=20 P4PC_TURBO=1 P4PC_MENU_SCRIPT="$script" \
  timeout -s KILL 540 "$prog" "$P4PC_ELF" > profile/p4pc.log 2>&1)
rc=$?
if [ "$rc" -ne 0 ]; then
  echo "f12_report: game exited $rc"
  tail -n 30 "$work/profile/p4pc.log"
  exit 1
fi
if ! grep -Fq 'p4support: diagnostic report (F12) saved as p4pc-report-' "$work/profile/p4pc.log"; then
  echo "f12_report: the game did not report saving the zip"
  exit 1
fi
if grep -Fq '(no picture)' "$work/profile/p4pc.log"; then
  echo "f12_report: the zip was made without the picture"
  exit 1
fi
if ! grep -Fq 'native settings check f12-report: PASS' "$work/profile/p4pc.log"; then
  echo "f12_report: the harness did not see the saved report in crash-reports"
  exit 1
fi
"$py" "$here/f12_report_check.py" "$work/profile/crash-reports" "$work/menu_f12_notice.png" || exit 1
echo "f12_report: PASS F12 wrote the report zip with the picture, the logs, the settings and the mod list"
