"""The game's own words on what the party is after, chapter by chapter: a dump to read.

The loading screen's recap and the story's goals sit in the packs of
rc\\param\\purpose (the executable names nine of them, WorldDataGetPurposePacPath:
pointers at 0x480140..0x480160). Each pack holds tables in the cfg format
(cfgbin.py): ops whose numbers are the keys (chapter, step, ...) and whose
strings are the texts. This writes them all, op by op, so the keys can be read
against what the game logs ("chapter c step s"), and the Travel lines
(src/companion_lines.inc) can say what each moment really asks for.

It only reads: the extracted disc (disc\\, as Install.bat leaves it).
"""

from __future__ import annotations

import struct
from pathlib import Path

from . import archive, cfgbin

FOLDER = "rc\\param\\purpose\\"
# The executable's list of the purpose packs: nine pointers to their paths.
PATHS_AT, PATH_COUNT = 0x00480140, 9
# Big tables with nothing about the story (the bestiary's and the shops'):
# their entries are listed, not dumped.
NOT_STORY = ("btl_recorder", "gama_")
OTHER_LANGUAGES = ("_ja", "_fr", "_de", "_es", "_it")


def _elf_strings(elf: bytes, at: int, count: int) -> list[str]:
    """The strings that `count` pointers from address `at` point to."""
    if elf[:4] != b"\x7fELF":
        raise ValueError("not an ELF file")
    phoff = struct.unpack_from("<I", elf, 0x1C)[0]
    phentsize, phnum = struct.unpack_from("<HH", elf, 0x2A)
    loads = []
    for i in range(phnum):
        p_type, off, vaddr, _paddr, filesz, _memsz = struct.unpack_from("<6I", elf, phoff + i * phentsize)
        if p_type == 1 and filesz:
            loads.append((vaddr, off, filesz))

    def offset(addr: int) -> int:
        for vaddr, off, size in loads:
            if vaddr <= addr < vaddr + size:
                return off + addr - vaddr
        raise ValueError(f"{addr:#x} is not in the file")

    out = []
    for i in range(count):
        p = struct.unpack_from("<I", elf, offset(at + 4 * i))[0]
        o = offset(p)
        out.append(elf[o:elf.index(b"\0", o)].decode("latin-1"))
    return out


def _language_of(name: str) -> str | None:
    stem = name.lower().rsplit(".", 2)[0] if name.lower().endswith(".cfg.bin") else name.lower().rsplit(".", 1)[0]
    for lang in OTHER_LANGUAGES:
        if stem.endswith(lang):
            return lang
    return None


def _printable_runs(data: bytes, least: int = 6) -> list[str]:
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


def _value(v) -> str:
    if isinstance(v, str):
        return '"' + v.replace("\n", "\\n").replace('"', '\\"') + '"'
    if isinstance(v, float):
        return f"{v:g}"
    return "-" if v is None else str(v)


def entry_lines(name: str, data: bytes) -> list[str]:
    """One pack entry, written out: a table op by op, else its readable text."""
    ops = None
    if name.lower().endswith(".bin"):
        try:
            _, ops = cfgbin.parse(data)
        except (ValueError, struct.error, IndexError):
            ops = None
    if ops is not None:
        try:
            return [f"-- {name} ({len(data)} bytes, {len(ops)} ops)"] + [
                f"op {op.oid}: " + ", ".join(_value(v) for v in cfgbin.values(data, op)) for op in ops
            ]
        except (ValueError, struct.error, IndexError):
            pass
    lines = [f"-- {name} ({len(data)} bytes)"]
    lines += ["  " + run.replace("\r", "").replace("\n", "\\n") for run in _printable_runs(data)]
    return lines


def pack_lines(path: str, pack: bytes) -> list[str]:
    try:
        entries = archive.pac_entries(pack)
    except (struct.error, UnicodeDecodeError) as e:
        return [f"== {path}: not a readable pack ({e})"]
    lines = [f"== {path} ({len(pack)} bytes, {len(entries)} entries)"]
    whole = not any(word in path.lower() for word in NOT_STORY)
    for name, data in entries:
        if not whole or _language_of(name):
            lines.append(f"-- {name} ({len(data)} bytes): not written out")
            continue
        lines += entry_lines(name, data)
    return lines


def find_disc(candidates: list[Path]) -> Path | None:
    for disc in candidates:
        if any(disc.glob("DATA*_*.HD6")):
            return disc
    return None


def dump(disc: Path, elf_name: str) -> list[str]:
    """Every story-looking text of the purpose packs, as lines."""
    lines = []
    elf = disc / elf_name
    if elf.is_file():
        try:
            names = _elf_strings(elf.read_bytes(), PATHS_AT, PATH_COUNT)
            lines.append("The executable's purpose packs (WorldDataGetPurposePacPath 0..8):")
            lines += [f"  {i}: {n}" for i, n in enumerate(names)]
        except (ValueError, struct.error) as e:
            lines.append(f"The executable's purpose packs: not readable ({e})")
    else:
        lines.append(f"The executable's purpose packs: {elf_name} is not in {disc}")
    seen: dict[str, str] = {}
    for hd6 in sorted(disc.glob("DATA*_*.HD6")):
        dat = hd6.with_suffix(".DAT")
        if not dat.is_file():
            continue
        index = archive.hd6_index(hd6.read_bytes())
        for path, (offset, size) in sorted(index.items()):
            if not path.startswith(FOLDER) or path in seen:
                continue
            seen[path] = hd6.stem
            lines.append("")
            if _language_of(path):
                lines.append(f"== {path} (in {hd6.stem}): another language, not written out")
                continue
            with open(dat, "rb") as f:
                f.seek(offset)
                pack = f.read(size)
            if path.endswith(".pac"):
                lines += pack_lines(f"{path} (in {hd6.stem})", pack)
            else:
                lines += [f"== {path} (in {hd6.stem})"] + entry_lines(path.rsplit("\\", 1)[-1], pack)[1:]
    if not seen:
        lines.append(f"No file of {FOLDER} in the archives of {disc}")
    return lines
