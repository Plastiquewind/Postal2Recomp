/* POSTAL 2 or Paradise Lost: two programs from the same files.
 *
 * ParadiseLost.exe is Postal2.exe under another name, byte for byte, and its DLLs are the same too: the name and the folder
 * decide which settings, maps, menus and saves the engine takes. So the lifted Postal2.exe runs as either.
 *
 * On a PC the main menu's "Paradise Lost" starts the other program and ends this one (UWindowsClient::LaunchDLC). Here a note
 * in userdata names the program, the game ends as it would, GameActivity sees the note and has the launcher start the game
 * again, in a new process, and that start takes the note away. An old note is a restart that never came: Play means
 * POSTAL 2. */
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define PARADISE_LOST_FOLDER PORT_GAME_ROOT "\\Paradise Lost\\System"
#define PARADISE_LOST PARADISE_LOST_FOLDER "\\ParadiseLost.exe"
#define NOTE "next-program"                                 /* GameActivity.NEXT_PROGRAM */
#define FRESH 60                                            /* seconds */

static const char *program;
static char note[1100];

const char *port_game_program(void);
const char *port_game_program(void) { return program; }

void program_init(const char *userdata);
void program_init(const char *userdata)
{
    struct stat about;
    snprintf(note, sizeof note, "%s/" NOTE, userdata);
    if (stat(note, &about)) return;
    const long long age = (long long)time(NULL) - (long long)about.st_mtime;
    unlink(note);
    if (age < -FRESH || age > FRESH) return;
    if (!void_cwd_set(PARADISE_LOST_FOLDER)) { void_log("[game] Paradise Lost is not installed"); return; }
    program = PARADISE_LOST;
    /* The same arguments behind the other program's name. */
    static const char usual[] = "\"" PORT_GAME_EXE_PATH "\"";
    const char *given = getenv("VOID_COMMAND_LINE");
    char line[1024];
    snprintf(line, sizeof line, "\"" PARADISE_LOST "\"%s", given && !strncmp(given, usual, sizeof usual - 1) ? given + sizeof usual - 1 : "");
    setenv("VOID_COMMAND_LINE", line, 1);
    void_log("[game] this start is Paradise Lost");
}

int port_game_execute(const char *file, const char *parameters, const char *folder);
int port_game_execute(const char *file, const char *parameters, const char *folder)
{
    static const char name[] = "ParadiseLost.exe";
    const size_t length = strlen(file), tail = sizeof name - 1;
    (void)parameters; (void)folder;
    if (length < tail || strcasecmp(file + length - tail, name)) { void_log("[game] not started: %s", file); return 0; }
    FILE *f = fopen(note, "w");
    if (!f || fclose(f)) { void_log("[game] %s cannot be written", note); return 0; }
    void_log("[game] next: Paradise Lost");
    return 1;
}
