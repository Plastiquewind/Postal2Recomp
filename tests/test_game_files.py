"""android/game/game_files.c on the PC: the changed menus and the repaired renderer setting, with the installed game's files.

The code is built for ARM64 with the NDK, together with the host's archive reader, and runs under WSL's emulation. The
game's files are copied; the installation is only read. No device and no library build needed.

usage: python tests/test_game_files.py
"""
import os
from pathlib import Path
import shutil
import struct
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/game-files-test"
HOST = ROOT / "ext/android-win32-d3d9-host/host"
GAME = Path(os.environ.get("POSTAL2_DIR", "C:/Program Files (x86)/Steam/steamapps/common/POSTAL2Complete"))
CLANG = Path(os.environ.get("ANDROID_SDK_ROOT", Path.home() / "AppData/Local/Android/Sdk")) / \
    "ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
MAIN = r'''
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
void void_log(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); putchar('\n'); }
int __real_void_files_init(const char *g, const char *d) { (void)d; mkdir(g, 0775); return 7; }
int __wrap_void_files_init(const char *g, const char *d);
int main(int n, char **v)
{
    if (n > 3) {
        char fd[16];
        snprintf(fd, sizeof fd, "%d", open(v[3], O_RDONLY));
        setenv("PORT_MOUNT_GAME", v[4], 1); setenv("PORT_MOUNT_FD_GAME", fd, 1); setenv("PORT_PART_GAME", v[1], 1);
    }
    return __wrap_void_files_init(v[1], v[2]) != 7;
}
'''
DIRECT3D, OPENGL = b"\nRenderDevice=D3DDrv.D3DRenderDevice\r\n", b"\nRenderDevice=OpenGLDrv.OpenGLRenderDevice\r\n"
CHECKBOX = 0xFC87F


def wsl(path):
    path = Path(path).resolve()
    return f"/mnt/{path.drive[0].lower()}{path.as_posix()[2:]}"


def script_size(code):
    """Bytes in memory of a row of statements, for the few kinds of expression the change touches."""
    at = size = 0

    def reference():
        nonlocal at, size
        more = code[at] & 0x40
        at += 1
        while more:
            more = code[at] & 0x80
            at += 1
        size += 4

    def expression():
        nonlocal at, size
        token = code[at]
        at, size = at + 1, size + 1
        if token == 0x0F:                       # a = b
            expression(), expression()
        elif token == 0x01:                     # a variable of the object
            reference()
        elif token == 0x06:                     # jump
            at, size = at + 2, size + 2
        elif token == 0x1B:                     # a call by name, with its arguments up to 16
            reference()
            while code[at] != 0x16:
                expression()
            at, size = at + 1, size + 1
        elif token != 0x0B:                     # nothing
            raise ValueError(f"expression {token:02X}")

    while at < len(code):
        expression()
    return size


class GameFiles(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        shutil.rmtree(OUT, ignore_errors=True)
        OUT.mkdir(parents=True)
        (OUT / "host.h").write_text("#include <stdint.h>\nvoid void_log(const char *, ...);\n")
        (OUT / "main.c").write_text(MAIN)
        shutil.copy(ROOT / "android/game/game_files.c", OUT)          # beside the small host.h, not the real one
        cls.program = OUT / "game_files"
        subprocess.run([str(CLANG), "--target=aarch64-linux-android29", "-static", "-O1", "-Wall", "-Wextra", "-Werror", f"-I{OUT}",
                        str(OUT / "main.c"), str(OUT / "game_files.c"), str(HOST / "zipmount.c"), "-o", str(cls.program)], check=True)
        cls.shell = (GAME / "System/Shell.u").read_bytes()
        cls.settings = (GAME / "System/Postal2.ini").read_bytes().replace(OPENGL, DIRECT3D)
        assert cls.settings.count(DIRECT3D) == 1

    def start(self, shell, settings, archive=False):
        """The files as the game would find them: the menus' copy, the settings in the folder, and what was logged."""
        base = OUT / self.id().split(".")[-1]
        game, data = base / "game", base / "data"
        data.mkdir(parents=True, exist_ok=True)
        arguments = [wsl(game), wsl(data)]
        files = {name: content for name, content in (("System/Shell.u", shell), ("System/Postal2.ini", settings)) if content is not None}
        if archive:
            body, records = b"", b""
            for name, content in files.items():
                records += struct.pack("<QQIIQH", len(body), len(content), 0, 0, 0, len(name)) + name.encode()
                body += content
            (base / "game.zip").write_bytes(body)
            (base / "index").write_bytes((b"ZMI1" + struct.pack("<IQ", len(files), len(body))).ljust(48, b"\0") + records)
            arguments += [wsl(base / "game.zip"), wsl(base / "index")]
        else:
            for name, content in files.items():
                (game / name).parent.mkdir(parents=True, exist_ok=True)
                (game / name).write_bytes(content)
        said = subprocess.run(["wsl", "-d", "Ubuntu", "--", wsl(self.program), *arguments], capture_output=True, text=True, check=True).stdout
        self.assertEqual([], [str(p) for p in base.rglob("*.part")])
        read = lambda path: path.read_bytes() if path.exists() else None
        if not archive and shell is not None:
            self.assertEqual(shell, read(game / "System/Shell.u"), "the player's own file changed")
        return read(data / "Overlay/System/Shell.u"), read(game / "System/Postal2.ini"), said

    def test_menus_and_untouched_settings(self):
        menus, settings, said = self.start(self.shell, self.settings)
        self.assertEqual((len(self.shell), "", self.settings), (len(menus), said, settings))
        changed = [i for i, (a, b) in enumerate(zip(self.shell, menus)) if a != b]
        self.assertTrue(all(0x10863B <= i < 0x10863E or CHECKBOX <= i < CHECKBOX + 15 for i in changed), changed)
        before, after = self.shell[CHECKBOX:CHECKBOX + 15], menus[CHECKBOX:CHECKBOX + 15]
        self.assertEqual((27, 27), (script_size(before), script_size(after)))
        # The jump goes where the `if (PlatformIsWindows())` around both checkboxes ends: right behind this statement.
        self.assertEqual(b"\x07" + after[1:3], self.shell[CHECKBOX - 22:CHECKBOX - 19])

    def test_opengl_becomes_direct3d(self):
        for name, wrong in (("as written", OPENGL), ("other case", OPENGL.lower())):
            with self.subTest(name):
                self.assertEqual(self.settings.lower(), self.start(self.shell, self.settings.replace(DIRECT3D, wrong))[1].lower())

    def test_utf16_settings(self):
        text = lambda b: b"\xff\xfe" + b.decode("latin1").encode("utf-16-le")
        self.assertEqual(text(self.settings), self.start(self.shell, text(self.settings.replace(DIRECT3D, OPENGL)))[1])

    def test_archive(self):
        menus, settings, _ = self.start(self.shell, self.settings.replace(DIRECT3D, OPENGL), archive=True)
        self.assertEqual((0x06, self.settings), (menus[CHECKBOX], settings))

    def test_archive_with_good_settings_unpacks_nothing(self):
        self.assertIsNone(self.start(self.shell, self.settings, archive=True)[1])

    def test_another_version_and_missing_files(self):
        other = bytearray(self.shell)
        other[CHECKBOX] ^= 1
        menus, _, said = self.start(bytes(other), None)
        self.assertEqual((0x06, other[CHECKBOX]), (menus[0x10863B], menus[CHECKBOX]))
        self.assertIn('keeps "Use OpenGL Renderer"', said)
        menus, settings, said = self.start(b"nothing known", None)       # and the older copy goes away
        self.assertEqual((None, None), (menus, settings))


if __name__ == "__main__":
    unittest.main()
