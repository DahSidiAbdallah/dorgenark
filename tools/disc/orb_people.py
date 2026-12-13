"""What the game itself says about the orb people: a dump to read.

The maps take an orb person off once their reward is had (PR 31..35). The
game decides "already given" by itself, and not from a story flag that a talk
reads (Dah's orbs log, 2026-12-13), so the answer is in the game's own data:
which Info Edge memo or factory blueprint each orb person gives, and where the
game keeps that it was given. This writes, from the extracted disc:

  1. every op of every table (cfg.bin) in the archives whose numbers hold an
     orb person's id or orb flag, with the ops around it (the whole table when
     it is small), and every file whose name holds a person's id;
  2. the names of the archive files about people, talks, Info Edge and plans;
  3. the executable's strings about the same;
  4. the executable's code of the functions that decide a talk, give items,
     and list Info Edge entries (functions_main.csv names them).

It only reads: the extracted disc (disc\\, as Install.bat leaves it).
"""

from __future__ import annotations

import csv
import io
import struct
from pathlib import Path

from . import archive, cfgbin

# The orb people Dah's orbs log lists (person id, orb flag), 2026-12-13.
PEOPLE = {
    22234: ("Ulbor", 0x712),
    25233: ("Nommid", 0x701),
    22210: ("Misanna", 0x71A),
    22212: ("orb person 22212", 0x6E1),
}
# Whole tables up to this many ops; bigger ones get the ops around each match.
WHOLE_UP_TO, AROUND = 400, 20
# Files bigger than this are not tables or talks (movies, sounds, models).
BIGGEST = 16 * 1024 * 1024
NAME_WORDS = ("npc", "talk", "infoedge", "info_edge", "infoed", "memo", "plan", "blueprint", "orb", "cond", "ptalk")
STRING_WORDS = NAME_WORDS + ("info", "edge", "factory", "recipe", "item")
OTHER_LANGUAGES = ("_ja", "_fr", "_de", "_es", "_it")
# The executable's functions to write out, by the name functions_main.csv gives them.
FUNCTIONS = (
    "NpcDataRefreshCondsMaybe",
    "CharaInteractSetupMaybe",
    "CharaInteractRunAreaScriptMaybe",
    "CharaInteractTalkTextRequest",
    "CharaInteractTalkTextPoll",
    "CharaInteractModeUpdateMaybe",
    "GameFlowGetInteractTargetId",
    "InteractFindRowMaybe",
    "InteractRunObjectRowMaybe",
    "PtalkFindPairRowMaybe",
    "NpcTalkTextCmdEntryText",
    "NpcTalkTextCfgExec",
    "NpcTalkTextRequest",
    "NpcTalkTextCfgPath",
    "NpcTalkTextPacPath",
    "EvCmdNpcObjGetNpcId",
    "EvCmdInvAddItemMaybe",
    "EvCmdInvCountItem",
    "EvCmdInvAdjustItemCount",
    "EvCmdInvSpecialItemSwapMaybe",
    "EvCmdTreasureBoxGiveItem",
    "EvCmdSceneInfoGetRelated",
    "InfoEdgeDataLoad",
    "InfoEdgeCfgData",
    "InfoEdgeCfgDataNum",
    "InfoEdgeFillList",
    "InfoEdgeListOpen",
    "InfoEdgeListSelect",
    "InfoEdgeDebugUnlockAll",
    "StaticInitInfoEdgeMenu",
    "FactoryCompletionUpdate",
    "FactoryGetRequestPtr",
    "StaticInitFactoryParam",
)
LONGEST_FUNCTION = 0x1800


def targets() -> dict[int, str]:
    """The numbers to look for: each person's id and orb flag, with what it is."""
    out = {}
    for pid, (name, flag) in PEOPLE.items():
        out[pid] = f"{name}'s id"
        out[flag] = f"{name}'s orb flag {flag:#x}"
    return out


def _language_of(name: str) -> str | None:
    low = name.lower()
    stem = low[:-8] if low.endswith(".cfg.bin") else low.rsplit(".", 1)[0]
    for lang in OTHER_LANGUAGES:
        if stem.endswith(lang):
            return lang
    return None


def _value(v) -> str:
    if isinstance(v, str):
        return '"' + v.replace("\n", "\\n").replace('"', '\\"') + '"'
    if isinstance(v, float):
        return f"{v:g}"
    return "-" if v is None else str(v)


def _table(data: bytes):
    """[(op id, values)] of a cfg.bin, or None when it is not one."""
    try:
        _, ops = cfgbin.parse(data)
        return [(op.oid, cfgbin.values(data, op)) for op in ops]
    except (ValueError, struct.error, IndexError, UnicodeDecodeError):
        return None


def _hits(rows, want: dict[int, str]) -> list[tuple[int, str]]:
    """(row, what matched) for each wanted number an op holds (or its digits as a string)."""
    words = {str(n): what for n, what in want.items()}
    out = []
    for i, (_, vals) in enumerate(rows):
        for v in vals:
            if isinstance(v, int) and v in want:
                out.append((i, want[v]))
            elif isinstance(v, str) and v.strip() in words:
                out.append((i, words[v.strip()]))
    return out


def _printable_runs(data: bytes, least: int = 4) -> list[str]:
    runs, cur = [], bytearray()
    for b in data:
        if 0x20 <= b < 0x7F or b in (0x0A, 0x0D, 0x09):
            cur.append(b)
            continue
        if len(cur) >= least:
            runs.append(cur.decode("latin-1"))
        cur.clear()
    if len(cur) >= least:
        runs.append(cur.decode("latin-1"))
    return runs


def file_lines(path: str, data: bytes, want: dict[int, str]) -> list[str]:
    """What one file says about the orb people: [] when nothing."""
    short = path.rsplit("\\", 1)[-1].rsplit(">", 1)[-1]
    by_name = [what for n, what in want.items() if n > 0xFFF and str(n) in short]
    rows = _table(data)
    if rows is None:
        if not by_name:
            return []
        lines = [f"== {path} ({len(data)} bytes), its name holds {', '.join(by_name)}; its readable text:"]
        return lines + ["  " + r.replace("\r", "").replace("\n", "\\n") for r in _printable_runs(data)]
    hits = _hits(rows, want)
    if not hits and not by_name:
        return []
    why = [what for _, what in hits] + by_name
    lines = [f"== {path} ({len(data)} bytes, {len(rows)} ops); holds {', '.join(sorted(set(why)))}"]
    marked = {i for i, _ in hits}
    if len(rows) <= WHOLE_UP_TO or (by_name and not hits):
        shown = range(len(rows))
    else:
        keep = set()
        for i in marked:
            keep.update(range(max(0, i - AROUND), min(len(rows), i + AROUND + 1)))
        shown = sorted(keep)
    last = -1
    for i in shown:
        if last >= 0 and i != last + 1:
            lines.append("  ...")
        oid, vals = rows[i]
        lines.append(f"{'>' if i in marked else ' '} {i:5d} op {oid}: " + ", ".join(_value(v) for v in vals))
        last = i
    return lines


def _entries(path: str, data: bytes, depth: int = 0):
    """(path, data) of a file, and of each file in it when it is a pack."""
    if path.lower().endswith(".pac") and depth < 3:
        try:
            entries = archive.pac_entries(data)
        except (struct.error, UnicodeDecodeError):
            entries = []
        for name, sub in entries:
            if _language_of(name):
                continue
            yield from _entries(f"{path} > {name}", sub, depth + 1)
        return
    yield path, data


def scan_archives(disc: Path, want: dict[int, str]) -> tuple[list[str], list[str]]:
    """(lines about the orb people, names of files about people and talks)."""
    found, names, seen = [], [], set()
    for hd6 in sorted(disc.glob("DATA*_*.HD6")):
        dat = hd6.with_suffix(".DAT")
        if not dat.is_file():
            continue
        print(f"reading {dat.name} ...", flush=True)
        index = archive.hd6_index(hd6.read_bytes())
        with open(dat, "rb") as f:
            for path, (offset, size) in sorted(index.items()):
                if path in seen or _language_of(path):
                    continue
                seen.add(path)
                low = path.lower()
                if any(w in low for w in NAME_WORDS):
                    names.append(f"{path} ({size} bytes, in {hd6.stem})")
                if size > BIGGEST or not (low.endswith(".pac") or low.endswith(".bin") or any(w in low for w in NAME_WORDS)):
                    continue
                f.seek(offset)
                data = f.read(size)
                for sub_path, sub in _entries(path, data):
                    shown = sub_path.replace(path, f"{path} (in {hd6.stem})", 1)
                    if sub_path != path and any(w in sub_path.lower().rsplit(">", 1)[-1] for w in NAME_WORDS):
                        names.append(f"{shown} ({len(sub)} bytes)")
                    lines = file_lines(shown, sub, want)
                    if lines:
                        found += [""] + lines
    return found, names


def _elf_loads(elf: bytes) -> list[tuple[int, int, int]]:
    if elf[:4] != b"\x7fELF":
        raise ValueError("not an ELF file")
    phoff = struct.unpack_from("<I", elf, 0x1C)[0]
    phentsize, phnum = struct.unpack_from("<HH", elf, 0x2A)
    loads = []
    for i in range(phnum):
        p_type, off, vaddr, _paddr, filesz, _memsz = struct.unpack_from("<6I", elf, phoff + i * phentsize)
        if p_type == 1 and filesz:
            loads.append((vaddr, off, filesz))
    return loads


def elf_strings(elf: bytes) -> list[str]:
    """The executable's strings about people, talks, Info Edge, plans and items, with their addresses."""
    out = []
    for vaddr, off, size in _elf_loads(elf):
        seg = elf[off:off + size]
        start = None
        for i, b in enumerate(seg):
            if 0x20 <= b < 0x7F:
                if start is None:
                    start = i
                continue
            if start is not None and b == 0 and i - start >= 4:
                s = seg[start:i].decode("latin-1")
                if any(w in s.lower() for w in STRING_WORDS):
                    out.append(f"{vaddr + start:08x}  \"{s}\"")
            start = None
    return out


def functions(csv_path: Path) -> dict[str, tuple[int, int]]:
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


def disassembly(elf_path: Path, csv_path: Path) -> list[str]:
    import mipsdis

    data, syms = mipsdis.load(str(elf_path), str(csv_path))
    mipsdis.GP = mipsdis.find_gp(data) or 0x485170
    found = functions(csv_path)
    lines = [f"gp = {mipsdis.GP:#x}"]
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
    return lines


def dump(disc: Path, elf_name: str, csv_path: Path) -> list[str]:
    want = targets()
    lines = ["What the game says about the orb people. Looked for:"]
    lines += [f"  {n} ({n:#x}): {what}" for n, what in sorted(want.items())]
    found, names = scan_archives(disc, want)
    lines += ["", "######## 1. Tables and files that name the orb people"]
    lines += found or ["(none)"]
    lines += ["", "######## 2. Archive files about people, talks, Info Edge and plans"]
    lines += names or ["(none)"]
    elf = disc / elf_name
    if not elf.is_file():
        lines += ["", f"######## 3-4. The executable: {elf_name} is not in {disc}"]
        return lines
    data = elf.read_bytes()
    lines += ["", "######## 3. The executable's strings about the same"]
    try:
        lines += elf_strings(data) or ["(none)"]
    except (ValueError, struct.error) as e:
        lines.append(f"not readable ({e})")
    lines += ["", "######## 4. The executable's code that decides a talk, gives items, lists Info Edge"]
    try:
        lines += disassembly(elf, csv_path)
    except (OSError, ValueError, struct.error) as e:
        lines.append(f"not readable ({e})")
    return lines
