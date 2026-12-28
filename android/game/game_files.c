/* The game's own files, changed before the game opens them. The player's folder or ZIP keeps its System/Shell.u as it is: a
 * changed copy goes into the overlay (userdata/Overlay), which the host reads in place of the game's files.
 *
 * System/Shell.u, the menus:
 * - The main menu without its advertisement for another game and its buttons for web sites, which MenuMain.AddSocialIcons
 *   creates. Its first `if (!PlatformIsWindows())` (JumpIfNot, 07) becomes a jump (06) to the function's end.
 * - The Video menu without "Use OpenGL Renderer": OpenGLDrv.dll is not lifted, so the game ended at every start once that
 *   was on. `OpenGLCheckbox = AddCheckbox(...)` in MenuVideo.CreateMenuContents becomes a jump behind itself, padded with
 *   expressions that never run: a script has one size in the file and one in memory, where a reference takes four bytes,
 *   and both have to stay. The rest of the menu already copes without the checkbox, which only Windows gets.
 * - The main menu never offers the multiplayer game, which is a program of its own that the port does not have: its
 *   `if (bShowMP)` becomes a jump. It offers Paradise Lost only when that is installed, by the same change to its
 *   `if (PlatformIsWindows())`.
 * - The question before Paradise Lost starts without "Yes + Create Shortcut": there is no desktop to put one on.
 * - "Quit to Desktop" in the pause menu reads "Exit", as in the main menu. A text keeps its length in the file, so zeros fill
 *   it up. The questions behind it and behind "Quit Game" lose the capital in "to Exit?" and "to Quit?".
 *
 * Paradise Lost has menus of its own (PLShell.u) that are built on these and read this same file. Its Paradise Lost/System/Shell.int
 * replaces some of the texts, the two questions among them, so they lose their capital there as well.
 *
 * System/Postal2.ini and Paradise Lost/System/ParadiseLost.ini: a player who turned the OpenGL renderer on, here or on a
 * PC, gets the Direct3D one back.
 *
 * The language chosen in the launcher (PORT_OPTION_GAME_LANGUAGE) is a folder of Steam's files, languages/<language> in the
 * game's own folder. The host reads it before the game's files, and so does this file, also for the start picture. */
#define _GNU_SOURCE                         /* memmem */
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SCRIPT "/System/Shell.u"
#define QUESTIONS "/Paradise Lost/System/Shell.int"
#define PARADISE_LOST "/Paradise Lost/System/PLGame.u"         /* the file the game itself looks for */

typedef struct {
    uint32_t place;
    const char *what;
    uint8_t length, before[17], after[17];
    uint8_t without_paradise_lost;          /* only when that is not installed */
} change_t;
static const change_t changes[] = {
    {0x10863B, "the main menu keeps its advertisement", 13,
     {0x07, 0x0D, 0x00, 0x81, 0x1C, 0xC9, 0x03, 0x16, 0x16, 0x04, 0x0B, 0x07, 0x3D},
     {0x06, 0xA2, 0x06, 0x81, 0x1C, 0xC9, 0x03, 0x16, 0x16, 0x04, 0x0B, 0x07, 0x3D}, 0},
    {0x0FC87F, "the Video menu keeps \"Use OpenGL Renderer\"", 15,
     {0x0F, 0x01, 0x6B, 0x0B, 0x1B, 0x0C, 0x01, 0x61, 0x2B, 0x01, 0x60, 0x2B, 0x01, 0x01, 0x16},   /* 27 bytes in memory */
     {0x06, 0xD3, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x0B, 0x0B, 0x0B, 0x0B}, 0},  /* 3 + 4 * 5 + 4 */
    {0x1081E1, "the main menu can offer the multiplayer game", 7,
     {0x07, 0x85, 0x01, 0x2D, 0x01, 0x72, 0x20}, {0x06, 0x85, 0x01, 0x2D, 0x01, 0x72, 0x20}, 0},
    {0x108214, "the main menu offers Paradise Lost, which is not installed", 11,
     {0x07, 0xDA, 0x01, 0x1C, 0xC9, 0x03, 0x16, 0x0F, 0x01, 0x4E, 0x20},
     {0x06, 0xDA, 0x01, 0x1C, 0xC9, 0x03, 0x16, 0x0F, 0x01, 0x4E, 0x20}, 1},
    {0x0B3BED, "a menu offers a shortcut on the desktop", 17,
     {0x0F, 0x01, 0x41, 0x1B, 0x1B, 0x03, 0x01, 0x51, 0x31, 0x01, 0x52, 0x31, 0x01, 0x01, 0x01, 0x04, 0x16},   /* 32 bytes */
     {0x06, 0x55, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x0B, 0x0B, 0x0B, 0x0B}, 0},  /* 3 + 5 * 5 + 4 */
    {0x037290, "the pause menu says \"Quit to Desktop\"", 15, "Quit to Desktop", "Exit", 0},
    {0x021874, "a question says \"to Exit?\"", 5, "Exit?", "exit?", 0},
    {0x021898, "a question says \"to Quit?\"", 5, "Quit?", "quit?", 0},
};

/* zipmount.c: the reader of a game that stays in its ZIP; the folder then holds only what has changed. */
typedef struct {
    uint64_t offset, size;
    uint32_t crc, flags;
    uint64_t time;
    const char *path;
    uint16_t length;
} zm_entry;
typedef struct zm_mount zm_mount;
extern zm_mount *zm_from_env(const char *part);
extern void zm_close(zm_mount *mount);
extern const zm_entry *zm_find(const zm_mount *mount, const char *path);
extern long long zm_pread(const zm_mount *mount, const zm_entry *entry, void *buffer, size_t size, uint64_t at);

static uint8_t *whole_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    struct stat about;
    uint8_t *data = NULL;
    if (!f) return NULL;
    if (!fstat(fileno(f), &about) && about.st_size > 0 && about.st_size < (16 << 20) && (data = malloc((size_t)about.st_size))) {
        *size = (size_t)about.st_size;
        if (fread(data, 1, *size, f) != *size) { free(data); data = NULL; }
    }
    fclose(f);
    return data;
}

/* The folder of the chosen language; 0 for English, which is the game itself, and for one that is not there. */
static int language_folder(const char *game, char *out, size_t cap)
{
    const char *language = getenv("PORT_OPTION_GAME_LANGUAGE");
    struct stat about;
    if (!language || !*language || strspn(language, "abcdefghijklmnopqrstuvwxyz") != strlen(language)) return 0;
    snprintf(out, cap, "%s/languages/%s", game, language);
    return !stat(out, &about) && S_ISDIR(about.st_mode);
}

/* A file of the game, `name` with its leading slash: in the chosen language, from the folder, or else from the ZIP. */
static uint8_t *game_file(const char *game, const zm_mount *zip, const char *name, size_t *size)
{
    char path[1100], language[1024];
    uint8_t *data = NULL;
    if (language_folder(game, language, sizeof language)) {
        snprintf(path, sizeof path, "%s%s", language, name);
        data = whole_file(path, size);
    }
    snprintf(path, sizeof path, "%s%s", game, name);
    if (!data) data = whole_file(path, size);
    const zm_entry *entry = !data && zip && access(path, F_OK) ? zm_find(zip, name + 1) : NULL;
    if (!entry || !entry->size || entry->size >= (16u << 20) || !(data = malloc((size_t)entry->size))) return data;
    *size = (size_t)entry->size;
    if (zm_pread(zip, entry, data, *size, 0) != (long long)*size) { free(data); data = NULL; }
    return data;
}

/* The same before the host has started, for the activity (splash.c). The caller frees it. */
uint8_t *game_picture(const char *game, const char *name, size_t *size);
uint8_t *game_picture(const char *game, const char *name, size_t *size)
{
    zm_mount *zip = zm_from_env("game");
    uint8_t *data = game_file(game, zip, name, size);
    zm_close(zip);
    return data;
}

/* All of it or nothing: the old file stays until the new one is complete. */
static int write_file(const char *path, const uint8_t *data, size_t size)
{
    char part[1110];
    snprintf(part, sizeof part, "%s.part", path);
    FILE *f = fopen(part, "wb");
    int good = f && fwrite(data, 1, size, f) == size;
    if (f && fclose(f)) good = 0;
    if (!good || rename(part, path)) { unlink(part); return 0; }
    return 1;
}

static int installed(const char *game, const zm_mount *zip, const char *name)
{
    char path[1100];
    snprintf(path, sizeof path, "%s%s", game, name);
    return !access(path, F_OK) || (zip && zm_find(zip, name + 1));
}

/* A changed file, `name` with its leading slash, goes where the host looks first; one that is there already stays. */
static void put_over(const char *userdata, const char *name, const uint8_t *data, size_t size)
{
    char path[1100];
    size_t old_size = 0;
    snprintf(path, sizeof path, "%s/Overlay%s", userdata, name);
    uint8_t *old = whole_file(path, &old_size);
    if (!old || old_size != size || memcmp(old, data, size)) {
        for (char *slash = path + strlen(userdata) + 1; (slash = strchr(slash, '/')) != NULL; ++slash) {
            *slash = 0;
            mkdir(path, 0775);
            *slash = '/';
        }
        if (!write_file(path, data, size)) void_log("[game] could not write %s: the menus stay as they are", path);
    }
    free(old);
}

static void change_questions(const char *game, const zm_mount *zip, const char *userdata)
{
    static const char *const words[] = {"want to Exit?", "want to Quit?"};
    size_t size = 0;
    int made = 0;
    uint8_t *data = game_file(game, zip, QUESTIONS, &size);
    for (size_t i = 0; data && i < sizeof words / sizeof *words; ++i) {
        uint8_t *at = memmem(data, size, words[i], strlen(words[i]));
        if (at) { at[8] |= 0x20; ++made; }                  /* the capital */
    }
    if (made) put_over(userdata, QUESTIONS, data, size);
    else {
        char path[1100];
        snprintf(path, sizeof path, "%s/Overlay" QUESTIONS, userdata);
        unlink(path);
    }
    free(data);
}

static void change_menus(const char *game, const zm_mount *zip, const char *userdata)
{
    const int paradise_lost = installed(game, zip, PARADISE_LOST);
    char to[1100];
    snprintf(to, sizeof to, "%s/Overlay" SCRIPT, userdata);
    size_t size = 0;
    int made = 0;
    uint8_t *data = game_file(game, zip, SCRIPT, &size);
    for (size_t i = 0; i < sizeof changes / sizeof *changes; ++i) {
        const change_t *c = &changes[i];
        if (c->without_paradise_lost && paradise_lost) continue;
        if (data && size >= c->place + c->length && !memcmp(data + c->place, c->before, c->length)) {
            memcpy(data + c->place, c->after, c->length);
            ++made;
        } else void_log("[game] Shell.u is %s: %s", data ? "another version" : "not readable", c->what);
    }
    if (!made) unlink(to);                                  /* a copy of an earlier version must not stand in for this one */
    else put_over(userdata, SCRIPT, data, size);
    free(data);
}

/* 1 when the text at `at` is `word`, in any case; `wide` is 2 for UTF-16, which the engine writes when it has to. */
static int reads(const uint8_t *data, size_t size, size_t at, const char *word, size_t wide)
{
    for (; *word; ++word, at += wide) {
        if (at + wide > size || (wide == 2 && data[at + 1])) return 0;
        uint8_t c = data[at];
        if (c >= 'A' && c <= 'Z') c |= 0x20;
        if (c != (*word >= 'A' && *word <= 'Z' ? *word | 0x20 : *word)) return 0;
    }
    return at >= size || data[at] == '\r' || data[at] == '\n' || data[at] == ' ' || data[at] == '\t';
}

static void direct3d_again(const char *game, const zm_mount *zip, const char *folder, const char *name)
{
    static const char wrong[] = "RenderDevice=OpenGLDrv.OpenGLRenderDevice", right[] = "RenderDevice=D3DDrv.D3DRenderDevice";
    size_t size = 0, found = 0;
    char settings[64];
    snprintf(settings, sizeof settings, "%s/%s", folder, name);
    uint8_t *data = game_file(game, zip, settings, &size);
    if (!data) return;                                      /* the game makes it from Default.ini */
    const size_t wide = size >= 2 && data[0] == 0xFF && data[1] == 0xFE ? 2 : 1;
    for (size_t at = wide == 2 ? 2 : 0, start = 1; at + wide <= size; at += wide) {
        if (start && reads(data, size, at, wrong, wide)) {
            const size_t end = at + (sizeof wrong - 1) * wide, length = (sizeof right - 1) * wide;
            for (size_t i = 0; i < sizeof right - 1; ++i) {
                data[at + i * wide] = (uint8_t)right[i];
                if (wide == 2) data[at + i * wide + 1] = 0;
            }
            memmove(data + at + length, data + end, size - end);
            size -= end - at - length;
            ++found;
        }
        start = data[at] == '\n' && (wide == 1 || !data[at + 1]);
    }
    if (found) {
        char path[1100];
        for (const char *end = folder; (end = strchr(end + 1, '/')) != NULL; ) {
            snprintf(path, sizeof path, "%s%.*s", game, (int)(end - folder), folder);
            mkdir(path, 0775);                              /* only a game in its ZIP lacks it */
        }
        snprintf(path, sizeof path, "%s%s", game, folder);
        mkdir(path, 0775);
        snprintf(path, sizeof path, "%s%s", game, settings);
        void_log(write_file(path, data, size) ? "[game] %s named the OpenGL renderer: Direct3D again"
                                              : "[game] %s names the OpenGL renderer and cannot be written", name);
    }
    free(data);
}

/* The folders come from the host's own start: the files have to be ready before the game opens them. */
extern void program_init(const char *userdata);
extern int __real_void_files_init(const char *game, const char *data);
int __wrap_void_files_init(const char *game, const char *data);
int __wrap_void_files_init(const char *game, const char *data)
{
    const int result = __real_void_files_init(game, data);  /* makes the folder of a game in its ZIP */
    char language[1024];
    if (language_folder(game, language, sizeof language)) {
        void_files_set_base_overlay(language);
        void_log("[game] language: %s", language);
    }
    zm_mount *zip = zm_from_env("game");
    change_menus(game, zip, data);
    change_questions(game, zip, data);
    direct3d_again(game, zip, "/System", "Postal2.ini");
    direct3d_again(game, zip, "/Paradise Lost/System", "ParadiseLost.ini");
    zm_close(zip);
    if (result) program_init(data);                         /* program.c: which of the two games starts */
    return result;
}
