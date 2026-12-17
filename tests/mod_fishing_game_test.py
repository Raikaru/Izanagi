#!/usr/bin/env python3
"""Real, separately admitted MOD_WITNESS proof of the riverbank fishing minigame (public issue 50); not a retail comparison.

From the private playthrough1120evening card, the witness.fishing-bite mod warps to the Samegawa riverbank (field 10
room 2) and the walk (tests/walks/fishing_bite_1120.walk) steps into the fishing area. The game's own
event starts the minigame (PROC_FISHING_INIT, the fishing.bin resources, the weather message, the bobber effect) and
the run goes on for thousands of frames, through the first bite of cmmScriptStepFishingRound. That step reads the
bobber effect's colour into a local (mdlEffectGetPackedColor) and, on arm64, ran with a corrupted frame pointer because
cmmScriptSpawnHandle's position vector overflowed its own stack slot: the first bite stopped the Android app with signal 11.
The run must reach the gate flip in the field without a crash report.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import mod_witness

SEED = "playthrough1120evening"
WALK = ROOT / "tests/walks/fishing_bite_1120.walk"
FIXTURE = ROOT / "tests/mod_fixtures/fishing_bite"
GATE = "30000,10:2"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--driver", nargs=argparse.REMAINDER, required=True)
    args = parser.parse_args()
    if os.environ.get("P4PC_INPUT") != "script" or os.environ.get("P4PC_MOD_WITNESS") != "1":
        raise ValueError("fishing proof requires explicit P4PC_INPUT=script and P4PC_MOD_WITNESS=1")
    if os.environ.get("P4PC_MODS") == "0" or os.environ.get("P4PC_PACKS") != "0":
        raise ValueError("fishing proof requires mods permitted and packs disabled")
    elf = Path(os.environ.get("P4PC_ELF", ""))
    iso = Path(os.environ.get("P4PC_ISO", ""))
    seed = Path(os.environ.get("P4PC_FISHING_SEED", str(elf.parent / "saves" / SEED)))
    if not elf.is_file() or not iso.is_file() or not (seed / "BASLUS-21782Save0").is_dir():
        print("mod_fishing: retail ELF/ISO or private playthrough1120evening seed unavailable", file=sys.stderr)
        return 77
    args.out.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="mod-fishing-", dir=args.out)).resolve()
    mod_witness.begin(work)
    outcome = "failed"
    try:
        card = work / "card" / "mc0"
        shutil.copytree(seed, card)
        mods = work / "mods"
        shutil.copytree(FIXTURE, mods / "witness.fishing-bite")
        config = work / "p4pc.ini"
        config.write_text("[mods]\nenabled=witness.fishing-bite\n", encoding="ascii")
        env = dict(os.environ, P4PC_CONFIG=str(config), P4PC_MOD_DIR=str(mods), P4PC_MODS="1", P4PC_PACKS="0",
                   P4PC_INPUT="script", P4PC_MOD_WITNESS="1", P4PC_ISO=str(iso.resolve()), P4PC_ELF=str(elf.resolve()),
                   P4PC_SAVE_DIR=str(card.parent), P4PC_SCENE_ARTIFACTS=str(work), P4PC_HIDDEN_WINDOW="1",
                   P4PC_OFFSCREEN="1", SDL_AUDIODRIVER="dummy", P4PC_TRAP_CONTINUE="1", P4PC_TURBO="2",
                   P4PC_VIRTUAL_CLOCK="1", P4PC_AUTOPRESS_FRAMES="1", P4PC_AUTOPRESS_LOAD="0",
                   P4PC_AUTOPRESS="cross@3000:2/120*300", P4PC_WALK_SCRIPT=str(WALK), P4PC_NEWGAME_GATE=GATE)
        if os.name != "nt" and not any("wine" in Path(part).name.lower() for part in args.driver[:-1]):
            env["SDL_VIDEODRIVER"] = "offscreen"
        for key in ("P4PC_REF_RGB", "P4PC_REF_MAX", "P4PC_CAPTURE_FRAMES", "P4PC_START_MENU", "P4PC_MOD_WITNESS_OUT",
                    "P4PC_MENU_SCRIPT"):
            env.pop(key, None)
        log = work / "game.log"
        with log.open("wb") as output:
            result = subprocess.run([*args.driver, str(elf.resolve())], cwd=work, env=env, stdout=output,
                                    stderr=subprocess.STDOUT, timeout=2400, check=False,
                                    creationflags=subprocess.IDLE_PRIORITY_CLASS if os.name == "nt" else 0)
        text = log.read_text(encoding="utf-8", errors="replace")
        assert "fatal signal" not in text and "CRASH signal" not in text, f"the game crashed; see {log}"
        assert result.returncode == 0, f"the game exited {result.returncode}; see {log}"
        assert "run_mode=mod-witness" in text and "reference_eligible=false" in text
        assert re.search(r"FISHING f=\d+ ARRIVED field=10 room=2", text), "the warp to the riverbank did not arrive"
        for needed in ("procedure start <PROC_FISHING_INIT>", "procedure start <PROC_FISHING_WEATHER>",
                       "end <PROC_FISHING_WEATHER>", "create effect resource"):
            assert needed in text, f"the fishing minigame never reached: {needed}"
        assert re.search(r"new-game gate PASS at flip \d+: field 10 room 2", text), "the run did not reach the gate in the field"
        outcome = "pass"
        print(f"mod_fishing_game: PASS mod_witness=true reference_eligible=false evidence={work}")
        return 0
    finally:
        mod_witness.finish(work, 0 if outcome == "pass" else 1, outcome=outcome)


if __name__ == "__main__":
    sys.exit(main())
