"""android/game/stat_saves.c with a made-up script and object: which saves wait, when they are written, and that the
script goes on as after the lifted SaveConfig. No device needed.

It links one object of the last library build (build/android/obj) into an ARM64 program and runs that under WSL's
emulation (qemu-user for aarch64).

usage: python tests/test_stat_saves.py
"""
import re
import subprocess
import sys

from test_music_decoder import CLANG, HOST, OBJECTS, ROOT, run, wsl

OUT = ROOT / "build/stat-test"


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    wrapped = re.findall(r"^WRAPPED\((sub_[0-9A-F]{8})\)", (ROOT / "android/game/stat_saves.c").read_text(), re.M)
    source = next(p for p in sorted((ROOT / "generated/core").glob("functions_*.c"))
                  if "\nvoid sub_98055620(void) {" in p.read_text(encoding="utf-8"))
    lifted = OBJECTS / "core" / (source.stem + ".o")
    if not lifted.is_file():
        raise SystemExit(f"build the library first: {lifted}")
    core = (HOST / "host/core.c").read_text(encoding="utf-8")
    (OUT / "core_state.inc").write_text(core[:core.index("int void_verbose;")])
    program = OUT / "stat_saves"
    # The object holds many other functions, whose references stay open: nothing here calls them.
    run([CLANG, "--target=aarch64-linux-android29", "-march=armv8.2-a", "-O2", "-w", "-static", "-fno-strict-aliasing", "-fwrapv",
         "-DRECOMP_X87_WINDOW", "-DRECOMP_PLAIN_STACK", "-DRECOMP_THREADED", f"-I{OUT}", f"-I{HOST / 'runtime'}", f"-I{HOST / 'host'}",
         f"-I{ROOT / 'android/game'}", f"-I{ROOT / 'generated'}", ROOT / "tests/stat_saves.c", lifted,
         *("-Wl,--wrap=" + name for name in wrapped), "-Wl,--unresolved-symbols=ignore-all", "-lm", "-o", program])
    failed = 0
    for setting in ("", "original"):
        result = subprocess.run(["wsl", "-d", "Ubuntu", "--", wsl(program), setting], capture_output=True, text=True)
        print((result.stdout + result.stderr).strip())
        failed |= result.returncode
    sys.exit(failed)


if __name__ == "__main__":
    main()
