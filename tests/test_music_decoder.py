"""The lifted Ogg Vorbis decoder against the game's own DLLs, on the game's music files. No device needed.

It links the objects of the last library build (build/android/obj) into an ARM64 program, runs that under WSL's
emulation (qemu-user for aarch64), and compares the samples with those of the original 32-bit DLLs. Each file is
compared for its first 30 seconds; --whole compares all of it (a few minutes).

usage: python tests/test_music_decoder.py [--whole] [NAME.ogg ...]
"""
from array import array
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import re
import subprocess
import sys

import pefile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
OUT = ROOT / "build/music-test"
OBJECTS = ROOT / "build/android/obj/generated"
HOST = ROOT / "ext/android-win32-d3d9-host"
GAME = Path(os.environ.get("POSTAL2_DIR", "C:/Program Files (x86)/Steam/steamapps/common/POSTAL2Complete"))
CLANG = Path(os.environ.get("ANDROID_SDK_ROOT", Path.home() / "AppData/Local/Android/Sdk")) / \
    "ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
MODULES = {"msvcr120": "msvcr120.dll", "ogg": "ogg.dll", "vorbis": "vorbis.dll", "vorbisfile": "vorbisfile.dll"}
POWERSHELL = r"C:\Windows\SysWOW64\WindowsPowerShell\v1.0\powershell.exe"     # 32 bits, as the DLLs
SCRIPT = r'''
$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @"
using System; using System.IO; using System.Runtime.InteropServices;
public static class V {
  [DllImport("kernel32", CharSet=CharSet.Unicode)] static extern bool SetDllDirectory(string p);
  [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate IntPtr R(IntPtr p, IntPtr s, IntPtr n, IntPtr u);
  [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int S(IntPtr u, long o, int w);
  [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int C(IntPtr u);
  [DllImport("vorbisfile.dll", CallingConvention=CallingConvention.Cdecl)] static extern int ov_open_callbacks(IntPtr u, IntPtr vf, IntPtr i, int n, R r, S s, C c, C t);
  [DllImport("vorbisfile.dll", CallingConvention=CallingConvention.Cdecl)] static extern int ov_read(IntPtr vf, byte[] b, int n, int e, int w, int g, out int at);
  public static void Go(string dir, string file, string to, long left) {
    SetDllDirectory(dir);
    FileStream f = File.OpenRead(file), o = File.Create(to); byte[] b = new byte[65536];
    R r = (p, s, n, u) => { int want = (int)s * (int)n; byte[] q = new byte[want]; int g = f.Read(q, 0, want); Marshal.Copy(q, 0, p, g); return (IntPtr)(g / (int)s); };
    S k = (u, a, w) => { f.Seek(a, (SeekOrigin)w); return 0; }; C c = u => 0; C t = u => (int)f.Position;
    IntPtr vf = Marshal.AllocHGlobal(4096); int at;
    int e = ov_open_callbacks((IntPtr)1, vf, IntPtr.Zero, 0, r, k, c, t);
    if (e != 0) throw new Exception("ov_open_callbacks " + e);
    for (int n; left > 0 && (n = ov_read(vf, b, (int)Math.Min(left, b.Length), 0, 2, 1, out at)) != 0; ) { if (n < 0) throw new Exception("ov_read " + n); o.Write(b, 0, n); left -= n; }
    o.Close(); GC.KeepAlive(r); GC.KeepAlive(k); GC.KeepAlive(c); GC.KeepAlive(t);
  }
}
"@
[V]::Go($env:P2_SYSTEM, $env:P2_FILE, $env:P2_TO, [long]$env:P2_BYTES)
'''


def run(command, **options):
    result = subprocess.run([str(c) for c in command], capture_output=True, text=True, errors="replace", **options)
    if result.returncode:
        raise SystemExit(f"{Path(str(command[0])).name} failed ({result.returncode}): {(result.stdout + result.stderr)[-3000:]}")
    return result.stdout.strip()


def wsl(path):
    path = Path(path).resolve()
    return f"/mnt/{path.drive[0].lower()}{path.as_posix()[2:]}"


def build():
    modules = {m["name"]: m for m in json.loads((ROOT / "config/modules.json").read_text(encoding="utf-8"))["modules"]}
    images, exports, tables = [], {}, []
    for name, file in MODULES.items():
        pe = pefile.PE(str(ROOT / "generated/input" / modules[name]["file"]))
        base, size = pe.OPTIONAL_HEADER.ImageBase, pe.OPTIONAL_HEADER.SizeOfImage
        (OUT / file).write_bytes(pe.get_memory_mapped_image().ljust(size, b"\0")[:size])
        images.append((file, base, size))
        exports[file] = {e.name.decode(): base + e.address for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.name}
        tables += [(e.dll.decode().lower(), i) for e in pe.DIRECTORY_ENTRY_IMPORT for i in e.imports if name != "msvcr120"]
    functions = []
    for line in (ROOT / "generated/dispatch.c").read_text().splitlines():
        match = re.search(r"\{0x([0-9A-F]{8})u, (sub_\w+)\}", line)
        if match and any(base <= int(match[1], 16) < base + size for _, base, size in images):
            functions.append((int(match[1], 16), match[2]))
    lines = [f'#include "{name}/functions.h"' for name in MODULES]
    lines += ["static const struct { uint32_t va; recomp_func_t code; } functions[] = {",
              *(f"    {{0x{va:08X}u, {code}}}," for va, code in sorted(functions)), "};"]
    lines += ["static const struct { const char *file; uint32_t base, size; } images[] = {",
              *(f'    {{"{file}", 0x{base:08X}u, 0x{size:X}u}},' for file, base, size in images), "};"]
    lines += ["static const struct { const char *name; uint32_t slot, target; } imports[] = {"]
    for dll, item in tables:
        name = item.name.decode()
        lines.append(f'    {{"{name}", 0x{item.address:08X}u, 0x{exports.get(dll, {}).get(name, 0):08X}u}},')
    lines += ["};"] + [f"#define {n.upper()} 0x{exports['vorbisfile.dll'][n]:08X}u"
                       for n in ("ov_open_callbacks", "ov_read", "ov_time_seek", "ov_clear")]
    (OUT / "test_functions.inc").write_text("\n".join(lines) + "\n")
    core = (HOST / "host/core.c").read_text(encoding="utf-8")
    (OUT / "core_state.inc").write_text(core[:core.index("int void_verbose;")])
    objects = [p for name in MODULES for p in sorted((OBJECTS / name).glob("*.o"))]
    if not objects:
        raise SystemExit("build the library first: no objects in build/android/obj/generated")
    program = OUT / "music_decoder"
    response = OUT / "link.rsp"
    response.write_text("\n".join(f'"{p.as_posix()}"' for p in objects))
    run([CLANG, "--target=aarch64-linux-android29", "-march=armv8.2-a", "-O2", "-w", "-static", "-fno-strict-aliasing", "-fwrapv",
         "-DRECOMP_X87_WINDOW", "-DRECOMP_PLAIN_STACK", "-DRECOMP_THREADED", f"-I{OUT}", f"-I{HOST / 'runtime'}", f"-I{HOST / 'host'}",
         f"-I{ROOT / 'android/game'}", f"-I{ROOT / 'generated'}", ROOT / "tests/music_decoder.c", f"@{response}", "-lm", "-o", program])
    return program


def check(program, path, limit):
    ours, original = OUT / (path.name + ".raw"), OUT / (path.name + ".ref")
    script = OUT / "original.ps1"
    environment = {**os.environ, "P2_SYSTEM": str(GAME / "System"), "P2_FILE": str(path), "P2_TO": str(original), "P2_BYTES": str(limit)}
    run([POWERSHELL, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script], env=environment)
    said = run(["wsl", "-d", "Ubuntu", "--", wsl(program), wsl(OUT), wsl(path), wsl(ours), str(limit)])
    a, b = array("h", ours.read_bytes()), array("h", original.read_bytes())
    most = max((abs(x - y) for x, y in zip(a, b)), default=-1)
    loud = max((abs(x) for x in b), default=0)
    good = len(a) == len(b) and 0 <= most <= 1 and loud > 100
    return good, f"{'same' if good else 'DIFFERENT'} {path.name}: {len(a)} and {len(b)} samples, loudest {loud}, largest difference {most}; {said}"


def main():
    names = [a for a in sys.argv[1:] if not a.startswith("--")]
    limit = 0x7FFFFFFF if "--whole" in sys.argv else 30 * 44100 * 4
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "original.ps1").write_text(SCRIPT, encoding="utf-8")
    program = build()
    files = [GAME / "Music" / n for n in names] or sorted((GAME / "Music").glob("*.ogg"))
    with ThreadPoolExecutor(8) as pool:
        results = list(pool.map(lambda p: check(program, p, limit), files))
    print("\n".join(text for _, text in results))
    sys.exit(not all(good for good, _ in results))


if __name__ == "__main__":
    main()
