"""Where the game keeps an orb person's reward: a second dump to read.

orb-people.txt (PR 36) showed what each orb person gives (their orb flag's
name: "NPC Essential Info: Factory 34" for Nommid, "... Seven-Star Sword 01"
for Ulbor) and that the game keeps an Info Edge entry, and a factory
blueprint, as known by a save flag of its own (InfoEdgeFillList tests an
entry's flag; FactoryCompletionUpdate tests a plan's). What it did not show is
which entry and which plan each orb person's talk gives. This writes, from the
extracted disc, whole:

  1. the Info Edge entries (infoedge_data_EN.txt, cmd_infoedge_en.txt);
  2. the factory plans (factory_plan_param_EN.cfg.bin);
  3. the names of the save flags (bit_flag_param_EN.cfg.bin);
  4. the talk tables, talk texts and talk conditions of Salgin and the
     Rockbelter Mine where the orb people stand (RZ01_B10npct*, BD03_B10npct*);
  5. the executable's code that runs a talk's scripts, and the tables of
     commands those scripts call, with the names functions_main.csv gives them.

The first run (2026-12-14) settled the blue orbs: each Info Edge memo's own text
names the person who gives it. It left the orange ones (Nommid, Dorban): which
"Obtained Factory Hint" flag a talk gives is in the factory's hint table
(factory_hint_param, beside the plans), and the materials a hint names are items.
So the factory pack is written whole, with the factory's menu texts, the item
tables, and a list of every file whose name speaks of a hint, a factory or items.

It only reads: the extracted disc (disc\\, as Install.bat leaves it).
"""

from __future__ import annotations

import csv
import io
import struct
from pathlib import Path

from . import archive, cfgbin

# (archive path, file inside it or "" for the archive file itself), lowercase; a file
# inside named with a trailing "*" is every file whose name starts so.
FILES = (
    ("menu\\rc\\static_rc_en.pac", "infoedge_data_en.txt"),
    ("menu\\cmd_infoedge_en.txt", ""),
    ("rc\\param\\purpose\\factory_2_en.pac", "*"),
    ("menu\\cmd_factory_en.txt", ""),
    ("rc\\param\\param_2_en.pac", "item*"),
    ("rc\\param\\param_2_en.pac", "bit_flag_param_en.cfg.bin"),
    ("rc\\param\\zone\\rz01_2_en.pac", "rz01_b10npct*"),
    ("rc\\param\\zone\\bd03_2_en.pac", "bd03_b10npct*"),
    ("rc\\param\\text\\rz01_text_2_en.pac", "rz01_b10npct*"),
    ("rc\\param\\text\\bd03_text_2_en.pac", "bd03_b10npct*"),
)
# Words that put a file in the list of names (section 0), wherever it is.
NAMED = ("hint", "factory", "item")
# The executable's functions to write out, by the name functions_main.csv gives them.
FUNCTIONS = (
    "ScriptExecOpStream",
    "ScriptOpSkipArgs",
    "VariantPoolAlloc",
    "NpcTalkTextCfgExec",
    "NpcTalkTextCmdEntryText",
    "PtalkTextCfgExec",
    "ItemGroupUnlock",
    "ItemGroupUnlockProgressGet",
    "ItemGroupUnlockProgressSet",
    "StateFlagSet",
    "StateFlagTest",
)
LONGEST_FUNCTION = 0x1800
# Data the functions above point at (lui/addiu pairs) is written out as words, this many.
TABLE_WORDS = 96
# The talk texts' commands (NpcTalkTextCfgExec registers them from here), as words.
TALK_COMMANDS = 0x00467F20


def _value(v) -> str:
    if isinstance(v, str):
        return '"' + v.replace("\n", "\\n").replace('"', '\\"') + '"'
    if isinstance(v, float):
        return f"{v:g}"
    return "-" if v is None else str(v)


def _wanted(inner: str, name: str) -> bool:
    low = name.lower().replace("/", "\\").rsplit("\\", 1)[-1]
    return low.startswith(inner[:-1]) if inner.endswith("*") else low == inner


def whole(path: str, data: bytes) -> list[str]:
    """A file whole: every op of a table, or every line of a text."""
    try:
        _, ops = cfgbin.parse(data)
        rows = [(op.oid, cfgbin.values(data, op)) for op in ops]
    except (ValueError, struct.error, IndexError, UnicodeDecodeError):
        rows = None
    if rows is not None:
        lines = [f"== {path} ({len(data)} bytes, {len(rows)} ops)"]
        return lines + [f"  {i:5d} op {oid}: " + ", ".join(_value(v) for v in vals) for i, (oid, vals) in enumerate(rows)]
    text = data.decode("utf-8", errors="replace") if data[:3] != b"\xef\xbb\xbf" else data[3:].decode("utf-8", errors="replace")
    lines = [f"== {path} ({len(data)} bytes, text)"]
    return lines + ["  " + line.rstrip("\r") for line in text.split("\n")]


def files(disc: Path) -> list[str]:
    """The FILES, whole, from the archives; each one missing is said."""
    out, found, named = [], set(), []
    for hd6 in sorted(disc.glob("DATA*_*.HD6")):
        dat = hd6.with_suffix(".DAT")
        if not dat.is_file():
            continue
        print(f"reading {dat.name} ...", flush=True)
        index = archive.hd6_index(hd6.read_bytes())
        with open(dat, "rb") as f:
            for path, (offset, size) in sorted(index.items()):
                low = path.lower().replace("/", "\\")
                if any(w in low for w in NAMED):
                    named.append(f"  {path} (in {hd6.stem}, {size} bytes)")
                if low.endswith(".pac") and any(w in low for w in ("purpose", "param_2", "static_rc")):
                    f.seek(offset)
                    try:
                        inside = [name for name, _ in archive.pac_entries(f.read(size))]
                    except (struct.error, UnicodeDecodeError):
                        inside = []
                    named += [f"  {path} (in {hd6.stem}) > {name}" for name in inside if any(w in name.lower() for w in NAMED)]
                for n, (outer, inner) in enumerate(FILES):
                    if low != outer:
                        continue
                    f.seek(offset)
                    data = f.read(size)
                    if not inner:
                        out += [""] + whole(f"{path} (in {hd6.stem})", data)
                        found.add(n)
                        continue
                    try:
                        entries = archive.pac_entries(data)
                    except (struct.error, UnicodeDecodeError):
                        entries = []
                    for name, sub in entries:
                        if _wanted(inner, name):
                            out += [""] + whole(f"{path} (in {hd6.stem}) > {name}", sub)
                            found.add(n)
    for n, (outer, inner) in enumerate(FILES):
        if n not in found:
            out += ["", f"== {outer}{' > ' + inner if inner else ''}: not found"]
    return ["", f"== files whose names speak of {', '.join(NAMED)} ({len(named)})"] + named + out


def _functions(csv_path: Path) -> dict[str, tuple[int, int]]:
    """name without its _address tail -> (start, end), for the functions to write out."""
    out = {}
    with open(csv_path, newline="") as f:
        r = csv.reader(f)
        next(r)
        for row in r:
            name, start, end = row[0], int(row[1], 16), int(row[2], 16)
            bare = name.rsplit("_", 1)[0] if "_" in name else name
            if bare in FUNCTIONS and bare not in out:
                out[bare] = (start, end)
    return out


def _pointed_at(mipsdis, data, start: int, end: int) -> list[int]:
    """The data addresses a function builds with lui then addiu (tables it indexes)."""
    high, out = {}, []
    for a in range(start, end, 4):
        w = mipsdis.word(data, a)
        if w is None:
            break
        op, rs, rt = w >> 26, (w >> 21) & 31, (w >> 16) & 31
        if op == 15:
            high[rt] = (w & 0xFFFF) << 16
        elif op == 9 and rs in high:
            target = (high[rs] + mipsdis.sx16(w & 0xFFFF)) & 0xFFFFFFFF
            if 0x00440000 <= target < 0x00500000 and target not in out:
                out.append(target)
    return out


def words(mipsdis, data, syms, at: int, count: int) -> list[str]:
    """`count` words from `at`, each with the function it names, if any."""
    lines = []
    for i in range(count):
        a = at + 4 * i
        w = mipsdis.word(data, a)
        if w is None:
            lines.append(f"{a:08x}  (past the file)")
            break
        name = mipsdis.symat(syms, w) if 0x00100000 <= w < 0x00480000 else ""
        lines.append(f"{a:08x}  {w:08x}" + (f"  {name}" if name else ""))
    return lines


def code(elf_path: Path, csv_path: Path) -> list[str]:
    import mipsdis

    data, syms = mipsdis.load(str(elf_path), str(csv_path))
    mipsdis.GP = mipsdis.find_gp(data) or 0x485170
    found = _functions(csv_path)
    lines = [f"gp = {mipsdis.GP:#x}"]
    tables = []
    for name in FUNCTIONS:
        if name not in found:
            lines.append(f"\n{name}: not in {csv_path.name}")
            continue
        start, end = found[name]
        cut = min(end, start + LONGEST_FUNCTION)
        buf = io.StringIO()
        mipsdis.disrange(data, syms, start, cut, out=buf)
        lines.append(f"\n==== {name} {start:08x}..{end:08x}" + (f" (first {cut - start:#x} bytes)" if cut < end else ""))
        lines += buf.getvalue().rstrip("\n").split("\n")
        tables += [(name, t) for t in _pointed_at(mipsdis, data, start, cut)]
    lines.append(f"\n==== the talk texts' commands, from {TALK_COMMANDS:08x}")
    lines += words(mipsdis, data, syms, TALK_COMMANDS, TABLE_WORDS)
    for name, at in tables:
        lines.append(f"\n==== data {name} points at, from {at:08x}")
        lines += words(mipsdis, data, syms, at, TABLE_WORDS)
    return lines


def dump(disc: Path, elf_name: str, csv_path: Path) -> list[str]:
    lines = ["Where the game keeps an orb person's reward (read-only dump)."]
    lines += ["", "######## 1-4. Info Edge entries, factory plans, flag names, the orb people's talks"]
    lines += files(disc)
    elf = disc / elf_name
    if not elf.is_file():
        lines += ["", f"######## 5. The executable: {elf_name} is not in {disc}"]
        return lines
    lines += ["", "######## 5. The executable's code that runs a talk's scripts, and their commands"]
    try:
        lines += code(elf, csv_path)
    except (OSError, ValueError, struct.error) as e:
        lines.append(f"not readable ({e})")
    return lines
