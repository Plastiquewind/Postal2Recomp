"""android/game/clean_up.c against the lifted originals, on made-up classes, structures, lists and references. No device needed.

It links a few objects of the last library build (build/android/obj) into an ARM64 program and runs that under WSL's
emulation (qemu-user for aarch64).

usage: python tests/test_clean_up.py [ROUNDS]
"""
import re
import subprocess
import sys

import pefile

from test_music_decoder import CLANG, HOST, OBJECTS, ROOT, run, wsl

OUT = ROOT / "build/clean-up-test"
LIFTED = ("9803FF20", "9807BBA0", "9807BCE0", "9807BE50", "9807BF70", "9807C0D0", "9807C0E0", "98031460", "98031540", "98071E20",
          "982F6C80")
TABLES = ("UStruct", "UArrayProperty", "UDelegateProperty", "UFixedArrayProperty", "UObjectProperty", "UIntProperty", "UStructProperty")


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    wanted, objects = set(LIFTED), []
    for module in ("core", "engine"):
        for source in sorted((ROOT / "generated" / module).glob("functions_*.c")):
            found = wanted & set(re.findall(r"^void sub_([0-9A-F]{8})\(void\) \{", source.read_text(encoding="utf-8"), re.M))
            if found:
                wanted -= found
                objects.append(OBJECTS / module / (source.stem + ".o"))
    if wanted or not all(o.is_file() for o in objects):
        raise SystemExit(f"build the library first: {sorted(wanted)}")
    pe = pefile.PE(str(ROOT / "generated/input/Core.dll"))
    base, size = pe.OPTIONAL_HEADER.ImageBase, pe.OPTIONAL_HEADER.SizeOfImage
    (OUT / "Core.dll").write_bytes(pe.get_memory_mapped_image().ljust(size, b"\0")[:size])
    exports = {(e.name or b"").decode(): base + e.address for e in pe.DIRECTORY_ENTRY_EXPORT.symbols}
    lines = [f"#define CORE_BASE 0x{base:08X}u", f"#define CORE_SIZE 0x{size:X}u"]
    lines += [f"#define TABLE_{t} 0x{exports[f'??_7{t}@@6B@']:08X}u" for t in TABLES]
    lines += ["#define LIFTED(X) " + " ".join(f"X({a})" for a in LIFTED if a != "9803FF20")]
    (OUT / "core_image.inc").write_text("\n".join(lines) + "\n")
    core = (HOST / "host/core.c").read_text(encoding="utf-8")
    (OUT / "core_state.inc").write_text(core[:core.index("int void_verbose;")])
    program = OUT / "clean_up"
    # The objects hold many other functions, whose references stay open: nothing here calls them.
    run([CLANG, "--target=aarch64-linux-android29", "-march=armv8.2-a", "-O2", "-w", "-static", "-fno-strict-aliasing", "-fwrapv",
         "-DRECOMP_X87_WINDOW", "-DRECOMP_PLAIN_STACK", "-DRECOMP_THREADED", f"-I{OUT}", f"-I{HOST / 'runtime'}", f"-I{HOST / 'host'}",
         f"-I{ROOT / 'android/game'}", f"-I{ROOT / 'generated'}", ROOT / "tests/clean_up.c", *objects,
         "-Wl,--wrap=sub_9803FF20", "-Wl,--unresolved-symbols=ignore-all", "-lm", "-o", program])
    rounds = sys.argv[1] if len(sys.argv) > 1 else "20000"
    result = subprocess.run(["wsl", "-d", "Ubuntu", "--", wsl(program), wsl(OUT), rounds], capture_output=True, text=True)
    print((result.stdout + result.stderr).strip())
    sys.exit(result.returncode)


if __name__ == "__main__":
    main()
