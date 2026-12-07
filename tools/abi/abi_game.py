"""What the ABI tools (retail_sigs.py, audit_*.py, check_abi.py) need to know about a game, read from the tree they run in.

The tools compare what the C declares with what the retail executable does. Per game they need the executable's $gp, the retail code and data ranges, and the function starts (and
sizes, where a list has them). A tree that keeps those in tools/gen_port.py (`GP_VALUE`, `CODE_RANGES` and `DATA_RANGES` as literal assignments: Izanagi)
needs no configuration. Anything else gives them in a JSON file named by $ABI_PROFILE:

    {"gp": 7770352, "code_ranges": [[1048576, 5429760]], "data_ranges": [[5429760, 7406672]]}

    gp, code and data ranges   tools/gen_port.py, or $ABI_PROFILE
    function starts, sizes     <decomp>/config/symbol_addrs.txt (`type:func`, `size:` where present), --functions <`addr size` table>, --starts <one address per line>
"""
import ast
import json
import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import mips2c_ee  # noqa: E402

def _assigned(text, name):
    """the literal a module-level `NAME = <literal>` assignment holds (a list of tuples, an int), else None"""
    m = re.search(r"(?m)^%s\s*=\s*(.+?)\s*(?:#.*)?$" % re.escape(name), text)
    if not m:
        return None
    try:
        return ast.literal_eval(m.group(1))
    except (ValueError, SyntaxError):
        return None


class Game:
    def __init__(self, root=None):
        self.root = Path(root) if root else ROOT
        profile = os.environ.get("ABI_PROFILE", "")
        self.gp, self.code_ranges, self.data_ranges = None, [], []
        if profile:
            d = json.loads(Path(profile).read_text())
            self.gp = d.get("gp")
            self.code_ranges = [tuple(r) for r in d.get("code_ranges", [])]
            self.data_ranges = [tuple(r) for r in d.get("data_ranges", [])]
        else:
            gp_path = self.root / "tools" / "gen_port.py"
            if gp_path.is_file():
                text = gp_path.read_text(encoding="utf-8")
                self.gp = _assigned(text, "GP_VALUE")
                self.code_ranges = [tuple(r) for r in (_assigned(text, "CODE_RANGES") or [])]
                self.data_ranges = [tuple(r) for r in (_assigned(text, "DATA_RANGES") or [])]

    def require_gp(self):
        if self.gp is None:
            sys.exit("abi_game: no $gp: tools/gen_port.py has no literal GP_VALUE and $ABI_PROFILE is not set")
        return self.gp

    def data_range(self, image_hi):
        """(lo, hi) of the retail data: everything between the end of the first code range and the end of the image"""
        lo = self.code_ranges[0][1] if self.code_ranges else 0
        return lo, image_hi

    def function_table(self, decomp=None, functions=None, size_col=1, starts=()):
        """({addr: size}, {function starts}) from the decomp's symbol lists and the optional tables"""
        sizes, found = {}, set()
        decomp = Path(decomp) if decomp else self.root / "decomp"
        for name in ("symbol_addrs.txt",):
            p = decomp / "config" / name
            if p.is_file():
                s, st = mips2c_ee.read_symbols(p)
                sizes.update(s)
                found |= st
        if functions:
            s = mips2c_ee.read_functions(functions, size_col)
            sizes.update(s)
            found |= set(s)
        for p in starts:
            found |= mips2c_ee.read_starts(p)
        return sizes, found


def load(root=None):
    return Game(root)
