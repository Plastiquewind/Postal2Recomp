"""Analyse and lift the pinned POSTAL 2 modules to C.

config/modules.json names every module with its SHA-256, the base it is lifted and loaded at and where the original
comes from. The originals are only read. Everything written to analysis/ and generated/ derives from the player's own
copy of the game and stays out of git.

usage: python tools/lift_postal2.py [--game FOLDER] [--module NAME ...] [--jobs N]

Per module: check the original, rebase it, find its functions (kept in analysis/ until the image or a tool changes),
lift them to generated/<name>, and at the end write generated/dispatch.c and generated/modules.inc. Afterwards run
ext/android-port-build/tools/make_pe_tables.py.
"""
import argparse
import bisect
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import time

from capstone import CS_ARCH_X86, CS_MODE_32, Cs
import pefile

ROOT = Path(__file__).resolve().parents[1]
LIFTER = ROOT / "ext/x86-recomp-lifter/tools"
PCRECOMP = ROOT / "ext/x86-recomp-lifter/reference/pcrecomp/tools"
ANALYSIS, GENERATED = ROOT / "analysis", ROOT / "generated"
STEAM = Path("C:/Program Files (x86)/Steam/steamapps/common/POSTAL2Complete")
sys.path.insert(0, str(LIFTER))

from lift_game import collect_functions, emit_dispatch, emit_functions  # noqa: E402
from pe_rebase import rebase_image  # noqa: E402


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def write_json(path, value):
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_text(json.dumps(value, indent=1, default=str) + "\n", encoding="utf-8")
    temporary.replace(path)


def modules():
    return json.loads((ROOT / "config/modules.json").read_text(encoding="utf-8"))["modules"]


def original(spec, game):
    """The module's file: in the game's folder, or for a Microsoft runtime in the Windows folder for 32-bit DLLs."""
    if spec["source"] == "game":
        return game / spec["path"]
    return Path(os.environ["SystemRoot"]) / "SysWOW64" / spec["file"]


def plain_copy(raw):
    """The engine's memcpy jumps into the middle of rows of movs instructions when the processor has SSE. Make each
    copy of it always take its other path, `rep movsd`. Returns the image and the number of copies changed."""
    changed, count = bytearray(raw), 0
    for row in re.finditer(rb"\xa5{15}\x8b\xcb", raw):
        at = max(raw.rfind(bytes((0x0F, 0x84, n, 1, 0, 0)), row.start() - 0x1D0, row.start()) for n in (0xD0, 0xD1))
        if at < 0:
            raise ValueError("the engine's memcpy looks different")
        changed[at:at + 2] = b"\x90\xe9"      # je -> nop, jmp
        count += 1
    return bytes(changed), count


def prepare(specs, game):
    """generated/input/<file>: each original at its base. Refuses changed files and overlapping modules."""
    (GENERATED / "input").mkdir(parents=True, exist_ok=True)
    ANALYSIS.mkdir(exist_ok=True)
    spans = []
    for spec in specs:
        raw = original(spec, game).read_bytes()
        if digest(raw) != spec["sha256"]:
            raise SystemExit(f"{spec['file']} differs from the pinned file (config/modules.json): "
                             f"{original(spec, game)}")
        header, base = pefile.PE(data=raw, fast_load=True), int(spec["base"], 0)
        if header.FILE_HEADER.Machine != 0x14C or header.OPTIONAL_HEADER.Magic != 0x10B:
            raise SystemExit(f"{spec['file']}: not a 32-bit x86 image")
        spans.append((base, base + header.OPTIONAL_HEADER.SizeOfImage, spec["name"]))
        image, old = raw, header.OPTIONAL_HEADER.ImageBase
        if old != base:
            image = rebase_image(raw, base)[0]
            if rebase_image(image, old)[0] != raw:
                raise SystemExit(f"{spec['file']}: rebasing back does not give the original")
        copies = 0
        if spec["source"] == "game":
            image, copies = plain_copy(image)
        if copies != spec.get("plain_copies", 0):
            raise SystemExit(f"{spec['file']}: {copies} copy routines changed, expected {spec.get('plain_copies', 0)}")
        target = GENERATED / "input" / spec["file"]
        if not target.is_file() or target.read_bytes() != image:
            target.write_bytes(image)
    spans.sort()
    for (_, end, first), (start, _, second) in zip(spans, spans[1:]):
        if end > start:
            raise SystemExit(f"{first} and {second} overlap")


def is_code(pe, va):
    section = pe.get_section_by_rva(va - pe.OPTIONAL_HEADER.ImageBase)
    return section is not None and bool(section.Characteristics & 0x20000000)


def roots_of(pe):
    """Exports, and relocated pointers into code from the non-code sections (vtables, callbacks, initializers)."""
    base, roots = pe.OPTIONAL_HEADER.ImageBase, set()
    exports = {base + e.address for e in getattr(getattr(pe, "DIRECTORY_ENTRY_EXPORT", None), "symbols", [])
               if not e.forwarder and is_code(pe, base + e.address)}
    for block in getattr(pe, "DIRECTORY_ENTRY_BASERELOC", []):
        for relocation in block.entries:
            section = pe.get_section_by_rva(relocation.rva) if relocation.type == 3 else None
            if section is None or section.Characteristics & 0x20000000:
                continue
            raw = pe.get_data(relocation.rva, 4)
            if len(raw) == 4 and is_code(pe, struct.unpack("<I", raw)[0]):
                roots.add(struct.unpack("<I", raw)[0])
    config = getattr(pe, "DIRECTORY_ENTRY_LOAD_CONFIG", None)
    table, count = (getattr(config.struct, "SEHandlerTable", 0), getattr(config.struct, "SEHandlerCount", 0)) \
        if config else (0, 0)
    if table and count:
        for (rva,) in struct.iter_unpack("<I", pe.get_data(table - base, count * 4)):
            roots.add(base + rva)
    return exports, roots


NOT_COMPILED = {"arpl", "bound", "into", "salc", "sldt", "str", "lsl", "lar", "ud2",
                "daa", "das", "aaa", "aas", "hlt", "in", "out", "insb", "insd", "outsb", "outsd"}


def looks_like_code(image, base, address, relocations, limit=512):
    """Linear decode from address reaches ret or jmp without data-like bytes.

    Strings and numeric tables decode as x86 too, but they hit `00 00`
    (add byte ptr [eax], al), an instruction no compiler emits, or a relocated
    pointer that straddles instruction boundaries long before any ret.
    """
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    offset = address - base
    window = bytes(image[offset:offset + limit * 15])
    expected = address
    for count, instruction in enumerate(md.disasm(window, address)):
        if count >= limit or instruction.address != expected:
            return False
        end = instruction.address + instruction.size
        expected = end
        if instruction.bytes[:2] == b"\x00\x00" or instruction.mnemonic in NOT_COMPILED:
            return False
        if instruction.mnemonic == "int3":
            return False
        for site in range(instruction.address - 3, end):
            if site in relocations and not (instruction.address < site and site + 4 <= end):
                return False
        if instruction.mnemonic in ("ret", "retn", "jmp"):
            return True
    return False


def merged_data_roots(pe, extents, starts):
    """Code pointers stored in data that the linker merged into an executable section.

    Microsoft-built DLLs keep .rdata (the IAT, CRT __xi/__xc initializer tables,
    vtables) inside .text. metadata_roots skips relocations in code sections, so
    functions referenced only from those tables are never lifted. A relocation
    whose site lies outside every known function extent is data; its target is
    a root when it is not inside a known body, not a PE data directory, and
    decodes as code.

    A target inside a known body is refused because the targets of a switch look
    the same. A run of adjacent pointers that no `jmp [register * 4 + table]`
    names is no switch, though, but a vtable or an initializer table, and the
    scan has taken the bodies of its entries for a part of their neighbours:
    those count.
    """
    base = pe.OPTIONAL_HEADER.ImageBase
    heads = [lo for lo, _ in extents]
    reach = []
    for _, hi in extents:
        reach.append(max(hi, reach[-1]) if reach else hi)

    def inside_extent(address):
        i = bisect.bisect_right(heads, address) - 1
        return i >= 0 and address < reach[i]

    directories = [(base + e.VirtualAddress, base + e.VirtualAddress + e.Size)
                   for e in pe.OPTIONAL_HEADER.DATA_DIRECTORY
                   if e.VirtualAddress and e.Size and e.name != "IMAGE_DIRECTORY_ENTRY_SECURITY"]
    relocations = {base + r.rva for block in getattr(pe, "DIRECTORY_ENTRY_BASERELOC", [])
                   for r in block.entries if r.type == 3}
    image = pe.get_memory_mapped_image()
    roots, refused = set(), set()
    for site in sorted(relocations):
        section = pe.get_section_by_rva(site - base)
        if section is None or not section.Characteristics & 0x20000000:
            continue
        if inside_extent(site) or inside_extent(site + 3):
            continue
        pointer = struct.unpack_from("<I", image, site - base)[0]
        if pointer in roots or pointer in refused or not is_code(pe, pointer):
            continue
        if pointer in starts:
            roots.add(pointer)
        elif (inside_extent(pointer) or pointer in relocations
              or any(lo <= pointer < hi for lo, hi in directories)
              or not looks_like_code(image, base, pointer, relocations)):
            refused.add(pointer)
        else:
            roots.add(pointer)
    sites = sorted(s for s in relocations if is_code(pe, s) and not inside_extent(s) and not inside_extent(s + 3))
    switches = {struct.unpack("<I", m.group(1))[0]
                for m in re.finditer(rb"\xff[\x24\xa4][\x80-\xbf\x85\x8d\x95\x9d\xad\xb5\xbd](.{4})", image, re.S)}
    runs = []
    for site in sites:
        if runs and site == runs[-1][-1] + 4 and site not in switches:
            runs[-1].append(site)
        else:
            runs.append([site])
    for run_ in runs:
        if run_[0] in switches:
            continue
        targets = {struct.unpack_from("<I", image, site - base)[0] for site in run_}
        for pointer in targets & refused:
            if (pointer not in relocations and not any(lo <= pointer < hi for lo, hi in directories)
                    and looks_like_code(image, base, pointer, relocations)):
                roots.add(pointer)
    return roots, len(refused - roots)


def jump_stubs(pe, functions):
    """{address: target} of the linker's `jmp function` stubs. Lifted by itself, a stub would become a second copy of
    its function, without the landing pad for exceptions; it is made another name of the function instead."""
    base, raw = pe.OPTIONAL_HEADER.ImageBase, pe.get_memory_mapped_image()
    direct = {}
    for address in functions:
        if raw[address - base] == 0xE9:
            target = address + 5 + struct.unpack_from("<i", raw, address - base + 1)[0]
            if target in functions and target != address:
                direct[address] = target
    stubs = {}
    for address in direct:
        target, seen = address, {address}
        while target in direct and direct[target] not in seen:
            target = direct[target]
            seen.add(target)
        if target not in direct:
            stubs[address] = target
    return stubs


def guest_setjmp(pe, out, expected):
    """Calls of the import _setjmp3 set the landing pad in the function that makes them (android/game/guest_setjmp.h)."""
    base, raw = pe.OPTIONAL_HEADER.ImageBase, pe.get_memory_mapped_image()
    slots = [i.address for d in pe.DIRECTORY_ENTRY_IMPORT for i in d.imports if i.name == b"_setjmp3"]
    calls = [f"RECOMP_CALL(sub_{base + m.start():08X});" for slot in slots
             for m in re.finditer(re.escape(b"\xff\x25" + struct.pack("<I", slot)), raw)]
    count = 0
    for path in out.glob("functions_*.c") if calls else ():
        text = path.read_text(encoding="utf-8")
        found = sum(text.count(call) for call in calls)
        if found:
            count += found
            for call in calls:
                text = text.replace(call, "RECOMP_EH_ENTER_SETJMP();")
            include = '#include "functions.h"\n'
            if text.count(include) != 1:
                raise ValueError(f"{path}: no place for guest_setjmp.h")
            path.write_text(text.replace(include, include + '#include "guest_setjmp.h"\n'), encoding="utf-8")
    if count != expected:
        raise ValueError(f"{count} calls of _setjmp3, expected {expected}")


def statistics_clocks(out, addresses):
    """The listed rdtsc instructions give 0: each is a slow reading for a page of statistics that nobody opens."""
    listed, seen = {f"{int(a, 0):08X}" for a in addresses}, set()
    reading = re.compile(r"= __rdtsc\(\);(?=[^\n]*/\* 0x([0-9A-F]{8}): rdtsc)")
    for path in sorted(out.glob("functions_*.c")) if listed else ():
        text = path.read_text(encoding="utf-8")
        found = listed & set(reading.findall(text))     # an instruction can be in several bodies
        if found:
            path.write_text(reading.sub(lambda m: "= 0;" if m[1] in found else m[0], text), encoding="utf-8")
            seen |= found
    if listed != seen:
        raise ValueError(f"no rdtsc at {', '.join(sorted(listed - seen))}")


def run(log, *command):
    with open(log, "w", encoding="utf-8") as out:
        code = subprocess.run([sys.executable, *map(str, command)], stdout=out, stderr=subprocess.STDOUT, cwd=ROOT,
                              creationflags=getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0)).returncode
    if code:
        raise RuntimeError(f"exit {code}, see {log}")


ANALYSIS_TOOLS = (PCRECOMP / "cpp/vtable_scan.py", PCRECOMP / "disasm/disasm32.py", LIFTER / "augment_catalog.py",
                  LIFTER / "gap_seeds.py")


def analyse(name, image):
    """analysis/<name>.aug.json (functions) and .gaps.json (starts in code that no scan reached)."""
    a = ANALYSIS
    stamp = {"image": digest(image.read_bytes()), "tools": [digest(t.read_bytes()) for t in ANALYSIS_TOOLS]}
    stamp_file = a / f"{name}.stamp.json"
    if stamp_file.is_file() and json.loads(stamp_file.read_text()) == stamp:
        return
    vtables, disasm, augment, gaps = ANALYSIS_TOOLS
    run(a / f"{name}.vt.log", vtables, image, "-o", a / f"{name}.vtables.json")
    run(a / f"{name}.dis.log", disasm, image, "-o", a / f"{name}.functions.json")
    run(a / f"{name}.aug.log", augment, image, a / f"{name}.functions.json", a / f"{name}.vtables.json",
        "-o", a / f"{name}.aug.json")
    run(a / f"{name}.gap.log", gaps, image, a / f"{name}.aug.json", "-o", a / f"{name}.gaps.json")
    write_json(stamp_file, stamp)


def lift(spec):
    name, file = spec["name"], spec["file"]
    image, out = GENERATED / "input" / file, GENERATED / name
    out.mkdir(parents=True, exist_ok=True)
    write_json(out / "report.json", {"status": "GENERATING"})
    pe = pefile.PE(str(image))
    base = pe.OPTIONAL_HEADER.ImageBase
    rows = json.loads((ANALYSIS / f"{name}.aug.json").read_text())["functions"]
    spans = [(base + d.VirtualAddress, base + d.VirtualAddress + d.Size) for d in pe.OPTIONAL_HEADER.DATA_DIRECTORY
             if d.VirtualAddress and d.Size and d.name != "IMAGE_DIRECTORY_ENTRY_SECURITY"]

    def data(va):
        return any(lo <= va < hi for lo, hi in spans)
    starts = {r["address"] for r in rows if r.get("entry_kind", "start") != "alias"}
    starts |= set(json.loads((ANALYSIS / f"{name}.gaps.json").read_text()))
    starts |= {int(a, 0) for a in spec.get("seeds", [])}
    exports, roots = roots_of(pe)
    starts = {s for s in starts | exports if not data(s)}
    extents = sorted((r["address"], r.get("end") or r["address"] + 1) for r in rows if not data(r["address"]))
    heads, reach = [lo for lo, _ in extents], []
    for _, hi in extents:
        reach.append(max(hi, reach[-1]) if reach else hi)

    def known(va):
        i = bisect.bisect_right(heads, va) - 1
        return va in starts or (i >= 0 and va < reach[i])
    kept = {r for r in roots if known(r)}
    if spec.get("merged_rdata"):
        raw = pe.get_memory_mapped_image()      # padding of zeros decodes too, and would hide the table behind it
        solid = [(lo, hi) for lo, hi in extents if raw[lo - base:lo - base + 2] != b"\0\0"]
        merged, refused = merged_data_roots(pe, solid, starts)
        print(f"{name}: {len(merged - kept)} roots from data merged into code, {refused} refused")
        kept |= merged
    tables = {int(t["address"], 0): (int(t["first_index"]), int(t["count"])) for t in spec.get("jump_tables", [])}
    _, imports, decoder, functions, rejected = collect_functions(
        image, [], (), label=file, compact=True, pointer_entries=kept | starts, jump_tables=tables, max_entries=400000)
    for module in getattr(pe, "DIRECTORY_ENTRY_DELAY_IMPORT", []):
        for symbol in module.imports:
            imports[symbol.address] = (module.dll.decode(),
                                       symbol.name.decode() if symbol.name else f"#{symbol.ordinal}")
    stubs = jump_stubs(pe, functions)
    for stub in stubs:
        del functions[stub]
    report = emit_functions(out, imports, decoder, functions, label=file, header_name="functions.h",
                            chunk_prefix="functions", additional_entries=stubs)
    with open(out / "functions.h", "a", encoding="utf-8") as header:
        header.write("".join(f"#define sub_{a:08X} sub_{b:08X}\n" for a, b in sorted(stubs.items())))
    for old in out.glob("functions_*.c"):
        if old.name not in report["sources"]:
            old.unlink()
    guest_setjmp(pe, out, spec.get("setjmp_calls", 0))
    statistics_clocks(out, spec.get("statistics_clocks", ()))
    report.update(status="GENERATED", module=file, original_sha256=spec["sha256"],
                  image_sha256=digest(image.read_bytes()), rejected_entries=rejected,
                  dropped_roots=[hex(r) for r in sorted(roots - kept)], jump_stubs=len(stubs),
                  dispatch_entries=[hex(f) for f in sorted([*functions, *stubs])])
    write_json(out / "report.json", report)
    print(f"{name}: {len(functions)} functions, {len(stubs)} stubs, {len(rejected)} rejected, "
          f"{len(roots - kept)} roots dropped")


def pipeline(spec):
    began, name = time.time(), spec["name"]
    try:
        analyse(name, GENERATED / "input" / spec["file"])
        log = ANALYSIS / f"{name}.lift.log"
        run(log, __file__, "--lift-one", name)
        print(f"OK   {log.read_text(encoding='utf-8').strip().splitlines()[-1]} ({time.time() - began:.0f} s)",
              flush=True)
        return True
    except Exception as error:
        print(f"FAIL {name}: {error}", flush=True)
        return False


def merge(specs):
    entries, headers, lines = [], [], []
    for spec in specs:
        report = json.loads((GENERATED / spec["name"] / "report.json").read_text())
        if report.get("status") != "GENERATED":
            raise SystemExit(f"{spec['name']} is not lifted")
        entries.extend(int(a, 0) for a in report["dispatch_entries"])
        headers.append(f"{spec['name']}/functions.h")
        lines.append('{"%s", "%s", %su, %d, 0},' % (spec["file"], spec["file"], spec["base"], spec["exe"]))
    emit_dispatch(GENERATED / "dispatch.c", entries, headers)
    (GENERATED / "modules.inc").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{len(specs)} modules, {len(entries)} entries")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--game", type=Path, default=STEAM, help="the installed game")
    parser.add_argument("--module", action="append", help="only this module (repeatable)")
    parser.add_argument("--jobs", type=int, default=5)
    parser.add_argument("--lift-one", help=argparse.SUPPRESS)
    args = parser.parse_args()
    specs = modules()
    by_name = {spec["name"]: spec for spec in specs}
    if args.lift_one:
        lift(by_name[args.lift_one])
        return
    if set(args.module or ()) - set(by_name):
        parser.error("unknown module: " + ", ".join(sorted(set(args.module) - set(by_name))))
    prepare(specs, args.game)
    wanted = [by_name[n] for n in args.module] if args.module else sorted(
        specs, key=lambda s: -(GENERATED / "input" / s["file"]).stat().st_size)      # the longest first
    with ThreadPoolExecutor(args.jobs) as pool:
        done = list(pool.map(pipeline, wanted))
    if not all(done):
        sys.exit(1)
    merge(specs)


if __name__ == "__main__":
    main()
