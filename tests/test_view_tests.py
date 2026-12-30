"""android/game/view_tests.c against the lifted originals, on random numbers. No device needed.

It links a few objects of the last library build (build/android/obj) into an ARM64 program and runs that under WSL's
emulation (qemu-user for aarch64).

usage: python tests/test_view_tests.py [ROUNDS]
"""
import json
from pathlib import Path
import re
import subprocess
import sys

import pefile

from test_music_decoder import CLANG, HOST, OBJECTS, ROOT, run, wsl

OUT = ROOT / "build/view-test"
MODULES = ("core", "engine", "d3ddrv")
LIFTED = ("98032990", "98B8A400")         # what the originals call


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    wrapped = re.findall(r"^WRAPPED\((sub_[0-9A-F]{8})\)", (ROOT / "android/game/view_tests.c").read_text(), re.M)
    wanted = {*wrapped, *("sub_" + a for a in LIFTED)}
    specs = {m["name"]: m for m in json.loads((ROOT / "config/modules.json").read_text(encoding="utf-8"))["modules"]}
    images, objects = [], []
    for name in MODULES:
        file = specs[name]["file"]
        pe = pefile.PE(str(ROOT / "generated/input" / file), fast_load=True)
        size = pe.OPTIONAL_HEADER.SizeOfImage
        (OUT / file).write_bytes(pe.get_memory_mapped_image().ljust(size, b"\0")[:size])
        images.append(f'    {{"{file}", 0x{pe.OPTIONAL_HEADER.ImageBase:08X}u, 0x{size:X}u}},')
        for source in sorted((ROOT / "generated" / name).glob("functions_*.c")):
            found = wanted & set(re.findall(r"^void (sub_[0-9A-F]{8})\(void\) \{", source.read_text(encoding="utf-8"), re.M))
            if found:
                wanted -= found
                objects.append(OBJECTS / name / (source.stem + ".o"))
    if wanted or not all(o.is_file() for o in objects):
        raise SystemExit(f"build the library first: {sorted(wanted)} {[str(o) for o in objects if not o.is_file()]}")
    (OUT / "images.inc").write_text("\n".join(["static const struct { const char *file; uint32_t base, size; } images[] = {", *images, "};"]) + "\n")
    core = (HOST / "host/core.c").read_text(encoding="utf-8")
    (OUT / "core_state.inc").write_text(core[:core.index("int void_verbose;")])
    program = OUT / "view_tests"
    # The objects hold many other functions, whose references stay open: nothing here calls them.
    run([CLANG, "--target=aarch64-linux-android29", "-march=armv8.2-a", "-O2", "-w", "-static", "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off",
         "-fno-math-errno", "-DRECOMP_X87_WINDOW", "-DRECOMP_PLAIN_STACK", "-DRECOMP_THREADED", f"-I{OUT}", f"-I{HOST / 'runtime'}", f"-I{HOST / 'host'}",
         f"-I{ROOT / 'android/game'}", f"-I{ROOT / 'generated'}", ROOT / "tests/view_tests.c", *objects,
         *("-Wl,--wrap=" + name for name in wrapped), "-Wl,--unresolved-symbols=ignore-all", "-lm", "-o", program])
    rounds = sys.argv[1] if len(sys.argv) > 1 else "50000"
    result = subprocess.run(["wsl", "-d", "Ubuntu", "--", wsl(program), wsl(OUT), rounds], capture_output=True, text=True)
    print((result.stdout + result.stderr).strip())
    sys.exit(result.returncode)


if __name__ == "__main__":
    main()
