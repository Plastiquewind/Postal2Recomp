"""android/game/program.c on the PC: which of the two programs a start is, and the note that asks for the other one.

Built for ARM64 with the NDK and run under WSL's emulation. No game files, no device.

usage: python tests/test_program.py
"""
import os
from pathlib import Path
import shutil
import subprocess
import time
import unittest

from test_game_files import CLANG, ROOT, wsl

OUT = ROOT / "build/program-test"
HEADER = r'''
#include <stdint.h>
#define PORT_GAME_ROOT "C:\\Game"
#define PORT_GAME_EXE_PATH PORT_GAME_ROOT "\\System\\Postal2.exe"
void void_log(const char *, ...);
int void_cwd_set(const char *);
'''
MAIN = r'''
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void void_log(const char *f, ...) { (void)f; }
static const char *folder = "System";
static int there;
int void_cwd_set(const char *p) { if (there) folder = p; return there; }
const char *port_game_program(void);
int port_game_execute(const char *, const char *, const char *);
void program_init(const char *);
int main(int n, char **v)                   /* userdata, installed, command line, file to start */
{
    there = v[2][0] == '1';
    setenv("VOID_COMMAND_LINE", v[3], 1);
    program_init(v[1]);
    const char *program = port_game_program();
    printf("%s|%s|%s|%d", program ? program : "-", folder, getenv("VOID_COMMAND_LINE"), n > 4 ? port_game_execute(v[4], "", 0) : -1);
    return 0;
}
'''
USUAL = r'"C:\Game\System\Postal2.exe"  -nostartupmovies'
OTHER = r"C:\Game\Paradise Lost\System"


class Program(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        shutil.rmtree(OUT, ignore_errors=True)
        OUT.mkdir(parents=True)
        (OUT / "host.h").write_text(HEADER)
        (OUT / "main.c").write_text(MAIN)
        shutil.copy(ROOT / "android/game/program.c", OUT)
        cls.program, cls.note = OUT / "program", OUT / "next-program"
        subprocess.run([str(CLANG), "--target=aarch64-linux-android29", "-static", "-O1", "-Wall", "-Wextra", "-Werror", f"-I{OUT}",
                        str(OUT / "main.c"), str(OUT / "program.c"), "-o", str(cls.program)], check=True)

    def setUp(self):
        self.note.unlink(missing_ok=True)

    def start(self, installed="1", line=USUAL, file=None):
        # Through a file: a command line of WSL would lose the backslashes.
        quote = lambda text: "'" + text + "'"
        words = [wsl(self.program), wsl(OUT), installed, line] + ([file] if file else [])
        (OUT / "run.sh").write_text(" ".join(map(quote, words)) + "\n", newline="\n")
        return subprocess.run(["wsl", "-d", "Ubuntu", "--", "sh", wsl(OUT / "run.sh")], capture_output=True, text=True, check=True).stdout.split("|")

    def test_a_usual_start(self):
        self.assertEqual(["-", "System", USUAL, "-1"], self.start())

    def test_paradise_lost_once(self):
        self.assertEqual("1", self.start(file="..\\Paradise Lost\\System\\ParadiseLost.exe")[3])
        self.assertTrue(self.note.exists())
        self.assertEqual([OTHER + "\\ParadiseLost.exe", OTHER, f'"{OTHER}\\ParadiseLost.exe"  -nostartupmovies', "-1"], self.start())
        self.assertFalse(self.note.exists())
        self.assertEqual("-", self.start()[0])

    def test_other_programs_do_not_start(self):
        self.assertEqual("0", self.start(file="ShareThePain\\System\\Postal2MP.exe")[3])
        self.assertEqual("0", self.start(file="http://example.com")[3])
        self.assertFalse(self.note.exists())

    def test_an_old_note_and_a_missing_game(self):
        self.note.touch()
        os.utime(self.note, (time.time() - 600,) * 2)
        self.assertEqual("-", self.start()[0])
        self.assertFalse(self.note.exists())
        self.note.touch()
        self.assertEqual(["-", "System", USUAL, "-1"], self.start(installed="0"))


if __name__ == "__main__":
    unittest.main()
