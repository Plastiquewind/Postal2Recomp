"""android/game/loads.c with made-up packages: which working copies of saves the engine may not delete. No device and no
library build needed; it runs as an ARM64 program under WSL's emulation (qemu-user for aarch64).

usage: python tests/test_loads.py
"""
import subprocess
import sys

from test_music_decoder import CLANG, HOST, ROOT, run, wsl

OUT = ROOT / "build/loads-test"


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    core = (HOST / "host/core.c").read_text(encoding="utf-8")
    (OUT / "core_state.inc").write_text(core[:core.index("int void_verbose;")])
    program = OUT / "loads"
    run([CLANG, "--target=aarch64-linux-android29", "-march=armv8.2-a", "-O2", "-w", "-static", "-fno-strict-aliasing", "-fwrapv",
         "-DRECOMP_X87_WINDOW", "-DRECOMP_PLAIN_STACK", "-DRECOMP_THREADED", f"-I{OUT}", f"-I{HOST / 'runtime'}", f"-I{HOST / 'host'}",
         f"-I{ROOT / 'android/game'}", f"-I{ROOT / 'generated'}", ROOT / "tests/loads.c", "-lm", "-o", program])
    result = subprocess.run(["wsl", "-d", "Ubuntu", "--", wsl(program)], capture_output=True, text=True)
    print((result.stdout + result.stderr).strip())
    sys.exit(result.returncode)


if __name__ == "__main__":
    main()
