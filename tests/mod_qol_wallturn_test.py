#!/usr/bin/env python3
"""Game-free check of p4pc.qol's WALL TURN setting (public issue 41).

With the free field camera pressed against a wall while the player walks, the game moves it closer
(the clearance) and also turns it toward the wall's direction: FldCameraTaskUpdate stores the yaw it
still owes in FldCameraData.remainingYaw (+0x2AC), turns the camera through FldCameraSetDistance(task,
degrees) (3 degrees an update) and subtracts that turn from remainingYaw. The setting
`camera_wall_turn` (Retail | Push in only, default Retail) hooks that setter: a call that is not
player control (FldEvent_StepMoveToward) and has an angle and owed yaw turns by nothing, and the owed
yaw is set to that angle so the game's own subtraction leaves zero. The clearance is never touched.

The real apply_wall_turn is cut out of mods/p4pc.qol/main.luau and run in the Luau VM
(luau_script_runner) over a synthetic camera task: no game and no retail byte. Checked:

  * three hooks (the player step before/after, the setter before), all disabled until the setting is
    Push in only; Retail turns by the game's angle and leaves the owed yaw to the game;
  * Push in only turns by nothing, leaves zero owed after the game's subtraction (either wall side and
    a last step smaller than 3 degrees) with exactly one f32 store at data + 0x2AC, writes nothing
    else (the camera distance is untouched) and logs the first held-back step;
  * a held L1/R1 or stick turn (inside the player step), a zero angle, nothing owed, a null task and
    a null data pointer are never touched; the next wall turn is held back again after the step;
  * the same choice twice does not re-enable; going back to Retail disables every hook; an unknown
    stored choice reads as Retail; a catalog that refuses the hooks leaves the setting inert and
    logged, never an error;
  * mod.ini declares the setting as a CAMERA-group choice, Retail first (the default).

    mod_qol_wallturn_test.py -- [emulator] luau_script_runner
"""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mods" / "p4pc.qol" / "main.luau"
INI = ROOT / "mods" / "p4pc.qol" / "mod.ini"
DRIVER = ROOT / "tests" / "mod_qol_wallturn_test.luau"
CASES = ("registered", "starts-disabled", "retail-untouched", "push-only-no-turn", "distance-untouched",
         "witness-line", "signs-and-last-step", "player-turn-untouched", "nothing-to-hold-back",
         "idempotent-and-back-to-retail", "unknown-choice", "refused-inert")


def compose(source, driver):
    """The shared helpers and the CAMERA WALL TURN block of main.luau in place of the driver's marker."""
    head = re.search(r"^local read = p4\.mem\.read\n.*?^local function schedule.*?^end\n", source, re.M | re.S)
    body = re.search(r"^local apply_wall_turn: .*?^end\)\(\)\n", source, re.M | re.S)
    assert head and body, "the wall turn block moved: update the slices"
    marker = "--@@SLICE@@\n"
    assert marker in driver
    return driver.replace(marker, "\n".join((head.group(0), body.group(0))))


def check_ini():
    text = INI.read_text(encoding="utf-8")
    section = re.search(r"^\[setting camera_wall_turn\]\n(.*?)(?=^\[|\Z)", text, re.M | re.S)
    assert section, "mod.ini declares no camera_wall_turn"
    fields = dict(re.findall(r"^(\w+) = (.*)$", section.group(1), re.M))
    assert fields["kind"] == "choice" and fields["group"] == "CAMERA", fields
    choices = [c.strip() for c in fields["choices"].split("|")]
    assert choices == ["Retail", "Push in only"] and fields["default"] == "Retail", fields
    assert len(fields["help"]) <= 511 and fields["label"] == "WALL TURN", fields
    source = MOD.read_text(encoding="utf-8")
    assert "local STEP_MOVE = 0x00174E10 " in source and "local CAMERA_TURN = 0x0016E8E0 " in source, "hook addresses moved"
    assert re.search(r'apply_wall_turn\(p4\.settings\.get\("camera_wall_turn"\) :: string\)', source)


def run(runner, work, refuse=False):
    chunk = work / "composed.luau"
    source = MOD.read_bytes().decode("utf-8").replace("\r\n", "\n")
    driver = DRIVER.read_bytes().decode("utf-8").replace("\r\n", "\n")
    if refuse:
        assert "false -- @@REFUSE@@" in driver
        driver = driver.replace("false -- @@REFUSE@@", "true")
    chunk.write_text(compose(source, driver), encoding="utf-8", newline="\n")
    result = subprocess.run([*runner, str(chunk)], capture_output=True, text=True, timeout=120)
    if result.returncode != 0:
        raise AssertionError(f"runner failed ({result.returncode}): {result.stderr}{result.stdout[-2000:]}")
    return result.stdout


def main(argv):
    runner = argv[argv.index("--") + 1:] if "--" in argv else argv
    if not runner:
        print(__doc__, file=sys.stderr)
        return 2
    check_ini()
    with tempfile.TemporaryDirectory() as tmp:
        output = run(runner, Path(tmp)) + run(runner, Path(tmp), refuse=True)
    seen = {}
    for line in output.splitlines():
        found = re.match(r"CASE (\S+) (ok|FAILED)\b", line)
        if found:
            seen[found.group(1)] = (found.group(2), line)
    for case in CASES:
        assert case in seen, (case, "no result", output[-1500:])
        assert seen[case][0] == "ok", seen[case][1]
    print("mod_qol_wallturn: Retail turns as the game does; Push in only turns by nothing and leaves nothing owed "
          "(one f32 store), player turns, null tasks, a refused hook and an unknown choice are untouched")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
