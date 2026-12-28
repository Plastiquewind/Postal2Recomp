"""android/game/game_files.c on the PC: the changed menus and the repaired renderer setting, with the installed game's files.

The code is built for ARM64 with the NDK, together with the host's archive reader, and runs under WSL's emulation. The
game's files are copied; the installation is only read. No device and no library build needed.

usage: python tests/test_game_files.py
"""
import os
from pathlib import Path
import re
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
void program_init(const char *d) { (void)d; }
void void_log(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); putchar('\n'); }
void void_files_set_base_overlay(const char *d) { printf("base overlay %s\n", d); }
int __real_void_files_init(const char *g, const char *d) { (void)d; mkdir(g, 0775); return 7; }
int __wrap_void_files_init(const char *g, const char *d);
unsigned char *game_picture(const char *g, const char *name, size_t *size);
int main(int n, char **v)
{
    if (n > 3) {
        char fd[16];
        snprintf(fd, sizeof fd, "%d", open(v[3], O_RDONLY));
        setenv("PORT_MOUNT_GAME", v[4], 1); setenv("PORT_MOUNT_FD_GAME", fd, 1); setenv("PORT_PART_GAME", v[1], 1);
    }
    size_t size = 0;                                        /* as the activity does, before the host starts */
    unsigned char *picture = game_picture(v[1], "/System/Postal2Splash.bmp", &size);
    char out[1100];
    snprintf(out, sizeof out, "%s/picture", v[2]);
    FILE *f = picture ? fopen(out, "wb") : NULL;
    if (f) { fwrite(picture, 1, size, f); fclose(f); }
    free(picture);
    return __wrap_void_files_init(v[1], v[2]) != 7;
}
'''
DIRECT3D, OPENGL = b"\nRenderDevice=D3DDrv.D3DRenderDevice\r\n", b"\nRenderDevice=OpenGLDrv.OpenGLRenderDevice\r\n"
CHECKBOX = 0xFC87F
SHORTCUT = 0xB3BED
PARADISE_LOST = 0x108214
# Where each change lies, and how many bytes may differ.
CHANGES = ((0x10863B, 3), (CHECKBOX, 15), (0x1081E1, 1), (SHORTCUT, 17), (0x37290, 15), (0x21874, 1), (0x21898, 1))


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
    picture = None                                          # the game's start picture, where a test wants one
    language = ("en", None)      # the choice, and the start picture in its folder
    menu_texts = {}                                         # folder with its slash: its shell.int
    countries = {}                                          # folder with its slash: the country in its Version.ini

    @classmethod
    def setUpClass(cls):
        shutil.rmtree(OUT, ignore_errors=True)
        OUT.mkdir(parents=True)
        (OUT / "host.h").write_text("#include <stdint.h>\nvoid void_log(const char *, ...);\nvoid void_files_set_base_overlay(const char *);\n")
        (OUT / "main.c").write_text(MAIN)
        shutil.copy(ROOT / "android/game/game_files.c", OUT)          # beside the small host.h, not the real one
        cls.program = OUT / "game_files"
        subprocess.run([str(CLANG), "--target=aarch64-linux-android29", "-static", "-O1", "-Wall", "-Wextra", "-Werror", f"-I{OUT}",
                        str(OUT / "main.c"), str(OUT / "game_files.c"), str(HOST / "zipmount.c"), "-o", str(cls.program)], check=True)
        cls.shell = (GAME / "System/Shell.u").read_bytes()
        cls.settings = (GAME / "System/Postal2.ini").read_bytes().replace(OPENGL, DIRECT3D)
        assert cls.settings.count(DIRECT3D) == 1
        cls.texts = (GAME / "Paradise Lost/System/Shell.int").read_bytes()

    def start(self, shell, settings, archive=False, paradise_lost=None):
        """The files as the game would find them: the menus' copy, the settings in the folder, and what was logged."""
        base = OUT / self.id().split(".")[-1]
        game, data = base / "game", base / "data"
        data.mkdir(parents=True, exist_ok=True)
        arguments = [wsl(game), wsl(data)]
        files = {name: content for name, content in (("System/Shell.u", shell), ("System/Postal2.ini", settings)) if content is not None}
        if self.picture is not None:
            files["System/Postal2Splash.bmp"] = self.picture
        language, start_picture = self.language
        for folder, country in self.countries.items():
            files[f"{folder}System/Version.ini"] = b"[Shell.ShellRootWindow]\r\nInstalledTitle=Postal2\r\nInstalledCountry=" + country + b"\r\nInstalledType=Steam\r\n"
        for folder, texts in self.menu_texts.items():
            files[f"{folder}System/shell.int"] = texts
        self.exit_texts = data / "Overlay/System/shell.int"
        if start_picture is not None:
            files[f"languages/{language}/System/Postal2Splash.bmp"] = start_picture
        if paradise_lost is not None:
            files["Paradise Lost/System/PLGame.u"] = b"installed"
            files["Paradise Lost/System/ParadiseLost.ini"] = paradise_lost
            files["Paradise Lost/System/Shell.int"] = self.texts
        self.shown = data / "picture"
        self.changed_texts = data / "Overlay/Paradise Lost/System/Shell.int"
        self.paradise_lost = game / "Paradise Lost/System/ParadiseLost.ini"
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
        said = subprocess.run(["wsl", "-d", "Ubuntu", "--", "env", f"PORT_OPTION_GAME_LANGUAGE={language}", wsl(self.program), *arguments], capture_output=True, text=True, check=True).stdout
        self.assertEqual([], [str(p) for p in base.rglob("*.part")])
        read = lambda path: path.read_bytes() if path.exists() else None
        if not archive and shell is not None:
            self.assertEqual(shell, read(game / "System/Shell.u"), "the player's own file changed")
        return read(data / "Overlay/System/Shell.u"), read(game / "System/Postal2.ini"), said

    def test_menus_and_untouched_settings(self):
        menus, settings, said = self.start(self.shell, self.settings, paradise_lost=self.settings)
        self.assertEqual((len(self.shell), "", self.settings), (len(menus), said, settings))
        changed = [i for i, (a, b) in enumerate(zip(self.shell, menus)) if a != b]
        self.assertTrue(all(any(at <= i < at + size for at, size in CHANGES) for i in changed), changed)
        self.assertTrue(all(menus[at] != self.shell[at] or at == 0x37290 for at, _ in CHANGES))
        self.assertEqual(b"\x10Exit" + b"\0" * 12, menus[0x3728F:0x372A0])
        for question in (b"Are you sure you want to exit?\0", b"Are you sure you want to quit?\0"):
            self.assertIn(question, menus)
        before, after = self.shell[CHECKBOX:CHECKBOX + 15], menus[CHECKBOX:CHECKBOX + 15]
        self.assertEqual((27, 27), (script_size(before), script_size(after)))
        # The jump goes where the `if (PlatformIsWindows())` around both checkboxes ends: right behind this statement.
        self.assertEqual(b"\x07" + after[1:3], self.shell[CHECKBOX - 22:CHECKBOX - 19])

    def test_no_desktop_shortcut(self):
        menus = self.start(self.shell, self.settings, paradise_lost=self.settings)[0]
        before, after = self.shell[SHORTCUT:SHORTCUT + 17], menus[SHORTCUT:SHORTCUT + 17]
        self.assertEqual((32, 32), (script_size(before), script_size(after)))
        # The jump goes behind the statement: the size of what comes before it in the script, and its own.
        script = self.shell.rindex(struct.pack("<I", 146), 0, SHORTCUT) + 4          # the function has 146 bytes in memory
        self.assertEqual(self.script_offset(script, SHORTCUT) + 32, struct.unpack("<H", after[1:3])[0])

    def script_offset(self, start, end):
        """For the assignments before the statement, whose values are bytes, variables and one call of the parent class."""
        self.assertEqual("0f01122c06 0f010a2402 1b1b015531011201 0a16 0f01012c06 0f01042402".replace(" ", ""), self.shell[start:end].hex())
        return 8 + 8 + (1 + 4 + 3 * 5 + 1) + 8 + 8

    def test_paradise_lost_is_offered_when_installed(self):
        self.assertEqual(0x06, self.start(self.shell, self.settings)[0][PARADISE_LOST])
        self.assertEqual(0x07, self.start(self.shell, self.settings, paradise_lost=self.settings)[0][PARADISE_LOST])
        self.assertEqual(0x07, self.start(self.shell, self.settings, archive=True, paradise_lost=self.settings)[0][PARADISE_LOST])

    def test_paradise_lost_has_the_questions_without_capitals(self):
        wanted = self.texts.replace(b"want to Exit?", b"want to exit?").replace(b"want to Quit?", b"want to quit?")
        self.assertNotEqual(self.texts, wanted)
        for archive in (False, True):
            with self.subTest(archive=archive):
                self.start(self.shell, self.settings, archive=archive, paradise_lost=self.settings)
                self.assertEqual(wanted, self.changed_texts.read_bytes())

    def test_paradise_lost_gets_direct3d_too(self):
        for archive in (False, True):
            with self.subTest(archive=archive):
                self.start(self.shell, self.settings, archive=archive, paradise_lost=self.settings.replace(DIRECT3D, OPENGL))
                self.assertEqual(self.settings, self.paradise_lost.read_bytes())

    def test_opengl_becomes_direct3d(self):
        for name, wrong in (("as written", OPENGL), ("other case", OPENGL.lower())):
            with self.subTest(name):
                self.assertEqual(self.settings.lower(), self.start(self.shell, self.settings.replace(DIRECT3D, wrong))[1].lower())

    def test_utf16_settings(self):
        text = lambda b: b"\xff\xfe" + b.decode("latin1").encode("utf-16-le")
        self.assertEqual(text(self.settings), self.start(self.shell, text(self.settings.replace(DIRECT3D, OPENGL)))[1])

    def test_start_picture(self):
        for archive in (False, True):
            with self.subTest(archive=archive):
                self.picture = (GAME / "System/Postal2Splash.bmp").read_bytes()
                self.assertEqual(0x06, self.start(self.shell, self.settings, archive=archive)[0][CHECKBOX])
                self.assertEqual(self.picture, self.shown.read_bytes())
                self.shown.unlink()
                shutil.rmtree(self.shown.parents[1])

    def test_language(self):
        """The chosen language's start picture; a language that is not there leaves the game's own."""
        for language, there in (("ru", True), ("ru", False), ("../x", False), ("en", False)):
            with self.subTest(language=language, there=there):
                self.picture, self.language = (GAME / "System/Postal2Splash.bmp").read_bytes(), (language, b"BM in Russian" if there else None)
                said = self.start(self.shell, self.settings)[2]
                self.assertEqual(b"BM in Russian" if there else self.picture, self.shown.read_bytes())
                self.assertEqual(there, f"/languages/{language}" in said)
                shutil.rmtree(self.shown.parents[1])

    def test_language_over_a_translated_game(self):
        """A game that is Russian itself stays so, whatever was chosen for an English one before."""
        for own, there in ((b"RU", False), (b"PT", False), (b"US", True), (b"GB", True)):
            for archive in (False, True):
                with self.subTest(own=own, archive=archive):
                    self.picture, self.language, self.countries = b"BM of the game", ("es", b"BM in Spanish"), {"": own, "languages/es/": b"ES"}
                    said = self.start(self.shell, self.settings, archive=archive)[2]
                    there_now = there and not archive       # a language is a folder, not a part of the ZIP
                    self.assertEqual(b"BM in Spanish" if there_now else self.picture, self.shown.read_bytes())
                    self.assertEqual(there_now, "/languages/es" in said)
                    shutil.rmtree(self.shown.parents[1])

    def test_speech_follows_the_language(self):
        """What the game would write at another country, but both lines at once; its own choice stays while the country does."""
        self.assertEqual((1, 1), (self.settings.count(b"\nbLocalizedDialog="), self.settings.count(b"\nSavedCountryCode=")))
        def settings(country, dialog):
            text = re.sub(rb"(\nbLocalizedDialog=)\w+", rb"\g<1>" + dialog, self.settings)
            return re.sub(rb"(\nSavedCountryCode=)\w*", rb"\g<1>" + country, text)
        wide = lambda b: b"\xff\xfe" + b.decode("latin1").encode("utf-16-le")
        self.countries = {"": b"US", "languages/ru/": b"RU", "languages/es/": b"ES"}
        for language, before, after in (("ru", (b"US", b"False"), (b"RU", b"True")), ("en", (b"RU", b"True"), (b"US", b"False")),
                                        ("es", (b"RU", b"True"), (b"ES", b"False")), ("ru", (b"RU", b"False"), (b"RU", b"False")),
                                        ("en", (b"", b"True"), (b"", b"True")), ("zh", (b"US", b"True"), (b"US", b"True"))):
            for form in (bytes, wide):
                with self.subTest(language=language, before=before, form=form.__name__):
                    self.language = (language, None)
                    self.assertEqual(form(settings(*after)), self.start(self.shell, form(settings(*before)))[1])

    def test_exit_in_the_languages_word(self):
        """The pause menu's entry, which no language translates, gets the main menu's word; the rest of the file stays."""
        def texts(quit_text, exit_text, more=""):
            return (f"\r\n[MenuGameSettings]\r\nQuitText=no\r\n[MenuGame]\r\nSaveText=\u0416\r\nQuitText={quit_text}\r\n{more}"
                    f"\r\n[MenuQuitExitConfirmation]\r\nExitGameText=no\r\n[MenuMain]\r\nExitGameText={exit_text}\r\n[MenuGameMulti]\r\n")
        russian, turkish = ("\u0412\u044b\u0439\u0442\u0438", "\u0412\u044b\u0445\u043e\u0434"), ("\u00c7\u0131k", "\u00c7\u0131k")
        for before, wanted in ((texts(*russian), russian[1]), (texts("Salir del juego", "Salir "), "Salir"), (texts(*turkish), "Oyundan \u00c7\u0131k"),
                               (texts(*russian, "DesktopQuitText=own\r\n"), None), ("\r\n[MenuMain]\r\nExitGameText=a\r\n", None)):
            for form, mark in (("utf-16-be", b"\xfe\xff"), ("utf-16-le", b"\xff\xfe")):
                with self.subTest(wanted=wanted, form=form):
                    self.language, self.menu_texts = ("ru", None), {"": b"[MenuGame]\r\nQuitText=Quit Game\r\n", "languages/ru/": mark + before.encode(form)}
                    self.start(self.shell, self.settings)
                    self.assertEqual(wanted is not None, self.exit_texts.exists())
                    if wanted:
                        after = before.replace("[MenuGame]\r\n", f"[MenuGame]\r\nDesktopQuitText={wanted}\r\n")
                        self.assertEqual(mark + after.encode(form), self.exit_texts.read_bytes())
        self.menu_texts = {"": b"\xfe\xff" + texts(*russian).encode("utf-16-be")}       # a PC folder that is Russian itself
        self.language, self.countries = ("en", None), {"": b"RU"}
        self.start(self.shell, self.settings)
        self.assertTrue(self.exit_texts.exists())
        self.menu_texts, self.countries = {"": b"[MenuGame]\r\nQuitText=Quit Game\r\n[MenuMain]\r\nExitGameText=Exit\r\n"}, {}
        self.start(self.shell, self.settings)                       # and English again
        self.assertFalse(self.exit_texts.exists())

    def test_exit_in_the_installed_game(self):
        texts = (GAME / "System/shell.int").read_bytes()
        if texts[:2] != b"\xfe\xff":
            self.skipTest("the installed game is English")
        self.menu_texts = {"": texts}
        self.start(self.shell, self.settings)
        before, after = (t.decode("utf-16").splitlines() for t in (texts, self.exit_texts.read_bytes()))
        word = next(line for line in before if line.startswith("ExitGameText=")).split("=", 1)[1].strip()
        at = before.index("[MenuGame]") + 1
        self.assertEqual(before[:at] + ["DesktopQuitText=" + word] + before[at:], after)

    def test_speech_in_an_archive(self):
        self.countries = {"": b"US"}
        russian = re.sub(rb"(\nbLocalizedDialog=)\w+", rb"\1True", re.sub(rb"(\nSavedCountryCode=)\w*", rb"\1RU", self.settings))
        english = re.sub(rb"(\nbLocalizedDialog=)\w+", rb"\1False", re.sub(rb"(\nSavedCountryCode=)\w*", rb"\1US", self.settings))
        self.assertEqual(english, self.start(self.shell, russian.replace(DIRECT3D, OPENGL), archive=True)[1])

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
