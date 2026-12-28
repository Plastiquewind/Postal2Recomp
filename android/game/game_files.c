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
 *   No language of the game translates that entry (DesktopQuitText), so in the others it takes the main menu's word for "Exit":
 *   the line is added to a copy of the language's System/shell.int.
 *
 * Paradise Lost has menus of its own (PLShell.u) that are built on these and read this same file. Its Paradise Lost/System/Shell.int
 * replaces some of the texts, the two questions among them, so they lose their capital there as well.
 *
 * System/Postal2.ini and Paradise Lost/System/ParadiseLost.ini: a player who turned the OpenGL renderer on, here or on a
 * PC, gets the Direct3D one back.
 * The game notices another language by itself, from the country in Version.ini, and then chooses between the English speech
 * with its additional lines and a translated one (bLocalizedDialog). But it saves only that choice at once and the country at a
 * clean end, so after an app that Android ended, English would stay without those lines. Both are written here before it looks.
 *
 * The language chosen in the launcher (PORT_OPTION_GAME_LANGUAGE) is a folder of Steam's files, languages/<language> in the
 * game's own folder. The host reads it before the game's files, and so does this file, also for the start picture. A game that
 * is in one of these languages itself (Version.ini) stays as it is: another one would replace only a part of its files. */
#define _GNU_SOURCE                         /* memmem */
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <uchar.h>
#include <unistd.h>

#define SCRIPT "/System/Shell.u"
#define QUESTIONS "/Paradise Lost/System/Shell.int"
#define TEXTS "/System/shell.int"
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

/* A file of the game, `name` with its leading slash, whatever language was chosen: from the folder, or else from the ZIP. */
static uint8_t *plain_file(const char *game, const zm_mount *zip, const char *name, size_t *size)
{
    char path[1100];
    snprintf(path, sizeof path, "%s%s", game, name);
    uint8_t *data = whole_file(path, size);
    const zm_entry *entry = !data && zip && access(path, F_OK) ? zm_find(zip, name + 1) : NULL;
    if (!entry || !entry->size || entry->size >= (16u << 20) || !(data = malloc((size_t)entry->size))) return data;
    *size = (size_t)entry->size;
    if (zm_pread(zip, entry, data, *size, 0) != (long long)*size) { free(data); data = NULL; }
    return data;
}

static void value_of(const uint8_t *data, size_t size, const char *key, char *out, size_t cap);

/* Whether the game's own files are in one of the other languages. port.json has the same countries for the launcher. */
static int translated(const char *game, const zm_mount *zip)
{
    static const char *const countries[] = {"RU", "ZH", "ES", "TR", "PT"};
    size_t size = 0;
    char country[8];
    uint8_t *data = plain_file(game, zip, "/System/Version.ini", &size);
    value_of(data, size, "InstalledCountry=", country, sizeof country);
    free(data);
    for (size_t i = 0; i < sizeof countries / sizeof *countries; ++i) if (!strcmp(country, countries[i])) return 1;
    return 0;
}

/* The folder of the chosen language; 0 for the game's own, and for one that is not there. */
static int language_folder(const char *game, const zm_mount *zip, char *out, size_t cap)
{
    const char *language = getenv("PORT_OPTION_GAME_LANGUAGE");
    struct stat about;
    if (!language || !*language || strspn(language, "abcdefghijklmnopqrstuvwxyz") != strlen(language)) return 0;
    snprintf(out, cap, "%s/languages/%s", game, language);
    return !stat(out, &about) && S_ISDIR(about.st_mode) && !translated(game, zip);
}

/* A file of the game, `name` with its leading slash: in the chosen language, from the folder, or else from the ZIP. */
static uint8_t *game_file(const char *game, const zm_mount *zip, const char *name, size_t *size)
{
    char path[1100], language[1024];
    uint8_t *data = NULL;
    if (language_folder(game, zip, language, sizeof language)) {
        snprintf(path, sizeof path, "%s%s", language, name);
        data = whole_file(path, size);
    }
    return data ? data : plain_file(game, zip, name, size);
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

/* The settings are UTF-16 when the engine had to write them so: a character then takes two bytes (`wide`). */
static size_t width(const uint8_t *data, size_t size) { return size >= 2 && data[0] == 0xFF && data[1] == 0xFE ? 2 : 1; }

static int same(uint8_t a, uint8_t b)
{
    if (a >= 'A' && a <= 'Z') a |= 0x20;
    if (b >= 'A' && b <= 'Z') b |= 0x20;
    return a == b;
}

/* The next line that starts with `key`, in any case: where its value starts, and in `end` where it ends; 0 without one. */
static size_t find_line(const uint8_t *data, size_t size, const char *key, size_t from, size_t *end)
{
    const size_t wide = width(data, size), length = strlen(key);
    int start = 1;
    for (size_t at = from ? from : wide == 2 ? 2 : 0; at + wide <= size; at += wide) {
        size_t i = 0;
        while (start && i < length && at + (i + 1) * wide <= size && same(data[at + i * wide], (uint8_t)key[i])
               && (wide == 1 || !data[at + i * wide + 1])) ++i;
        if (i == length) {
            for (at = *end = at + length * wide; *end + wide <= size && data[*end] != '\r' && data[*end] != '\n'; *end += wide) { }
            return at;
        }
        start = data[at] == '\n' && (wide == 1 || !data[at + 1]);
    }
    return 0;
}

/* A value as plain text, without spaces at its end; empty when there is none or it does not fit. */
static void value_of(const uint8_t *data, size_t size, const char *key, char *out, size_t cap)
{
    size_t end = 0, length = 0;
    size_t at = data ? find_line(data, size, key, 0, &end) : 0;
    const size_t wide = data ? width(data, size) : 1;
    if (at && (end - at) / wide < cap)
        for (; at < end; at += wide) out[length++] = (char)data[at];
    while (length && (out[length - 1] == ' ' || out[length - 1] == '\t')) --length;
    out[length] = 0;
}

/* Gives every line `key` the value; with `only`, just those that have that one. The number of changed lines. */
static int set_lines(uint8_t **data, size_t *size, const char *key, const char *only, const char *value)
{
    const size_t wide = width(*data, *size), length = strlen(value) * wide;
    int made = 0;
    for (size_t from = 0, at, end = 0; (at = find_line(*data, *size, key, from, &end)) != 0; from = end) {
        size_t old = end;
        while (old > at && ((*data)[old - wide] == ' ' || (*data)[old - wide] == '\t')) old -= wide;
        size_t i = 0;
        while (only && only[i] && at + i * wide < old && same((*data)[at + i * wide], (uint8_t)only[i])) ++i;
        if (only && (only[i] || at + i * wide != old)) continue;
        uint8_t *more = realloc(*data, *size + length);
        if (!more) break;
        *data = more;
        memmove(more + at + length, more + end, *size - end);
        for (i = 0; i < length; ++i) more[at + i] = wide == 2 && (i & 1) ? 0 : (uint8_t)value[i / wide];
        *size = *size - (end - at) + length;
        end = at + length;
        ++made;
    }
    return made;
}

/* The value of `key` in one section of a text file, without spaces at its end: its length, 0 without one. `start` is the
 * first line of the section. */
static size_t text_of(const uint8_t *data, size_t size, const char *section, const char *key, size_t *start, size_t *value)
{
    size_t end = 0, next = 0;
    if (!find_line(data, size, section, 0, &end)) return 0;
    while (end + 2 <= size && data[end] != '\n') end += 2;
    *start = end = end + 2 <= size ? end + 2 : size;
    const size_t after = find_line(data, size, "[", end, &next);
    const size_t at = find_line(data, size, key, end, &next);
    if (!at || (after && at > after)) return 0;
    while (next > at && (data[next - 2] == ' ' || data[next - 2] == '\t') && !data[next - 1]) next -= 2;
    *value = at;
    return next - at;
}

static void swap_bytes(uint8_t *data, size_t size)
{
    for (size_t i = 0; i + 2 <= size; i += 2) { const uint8_t first = data[i]; data[i] = data[i + 1]; data[i + 1] = first; }
}

/* The pause menu's "Exit" in a language of the game. Those files are UTF-16, in either byte order; the English ones are not. */
static void change_exit(const char *game, const zm_mount *zip, const char *userdata, const char *name)
{
    static const char16_t key[] = u"DesktopQuitText=", line_end[] = u"\r\n";
    static const char16_t exit_game[] = u"Oyundan \u00C7\u0131k";  /* Turkish has one word for both entries */
    const size_t key_size = sizeof key - 2, line_end_size = sizeof line_end - 2;
    size_t size = 0, section = 0, main_menu = 0, at = 0, quit = 0;
    int made = 0;
    uint8_t *data = game_file(game, zip, name, &size);
    const int big = data && size >= 2 && data[0] == 0xFE && data[1] == 0xFF;
    if (big) swap_bytes(data, size);
    if (data && width(data, size) == 2 && !text_of(data, size, "[MenuGame]", "DesktopQuitText=", &section, &at) && section) {
        size_t length = text_of(data, size, "[MenuMain]", "ExitGameText=", &main_menu, &at);
        const size_t quit_length = text_of(data, size, "[MenuGame]", "QuitText=", &section, &quit);
        const uint8_t *text = data + at;
        if (length && length == quit_length && !memcmp(text, data + quit, length)) {
            text = (const uint8_t *)exit_game;
            length = sizeof exit_game - 2;
        }
        const size_t more = key_size + length + line_end_size;
        uint8_t *longer = length ? malloc(size + more) : NULL;
        if (longer) {
            uint8_t *to = longer;
            memcpy(to, data, section); to += section;
            memcpy(to, key, key_size); to += key_size;
            memcpy(to, text, length); to += length;
            memcpy(to, line_end, line_end_size); to += line_end_size;
            memcpy(to, data + section, size - section);
            if (big) swap_bytes(longer, size + more);
            put_over(userdata, name, longer, size + more);
            free(longer);
            made = 1;
        }
    }
    if (!made && !strcmp(name, TEXTS)) {                    /* change_questions looks after the other one */
        char path[1100];
        snprintf(path, sizeof path, "%s/Overlay%s", userdata, name);
        unlink(path);
    }
    free(data);
}

static void change_settings(const char *game, const zm_mount *zip, const char *folder, const char *name)
{
    size_t size = 0, version_size = 0;
    char file[64], country[8], saved[8];
    snprintf(file, sizeof file, "%s/%s", folder, name);
    uint8_t *data = game_file(game, zip, file, &size);
    if (!data) return;                                      /* the game makes it from Default.ini */
    const int renderer = set_lines(&data, &size, "RenderDevice=", "OpenGLDrv.OpenGLRenderDevice", "D3DDrv.D3DRenderDevice");
    snprintf(file, sizeof file, "%s/Version.ini", folder);
    uint8_t *version = game_file(game, zip, file, &version_size);
    value_of(version, version_size, "InstalledCountry=", country, sizeof country);
    value_of(data, size, "SavedCountryCode=", saved, sizeof saved);
    free(version);
    int language = 0;
    if (*country && *saved && strcmp(country, saved)) {     /* the game's own rule, P2GameInfoSingle.CountryCodeCheck */
        const int speaks = !strcmp(country, "RU") || !strcmp(country, "ZH") || !strcmp(country, "PL");
        set_lines(&data, &size, "bLocalizedDialog=", NULL, speaks ? "True" : "False");
        language = set_lines(&data, &size, "SavedCountryCode=", NULL, country);
    }
    if (renderer || language) {
        char path[1100];
        for (const char *end = folder; (end = strchr(end + 1, '/')) != NULL; ) {
            snprintf(path, sizeof path, "%s%.*s", game, (int)(end - folder), folder);
            mkdir(path, 0775);                              /* only a game in its ZIP lacks it */
        }
        snprintf(path, sizeof path, "%s%s", game, folder);
        mkdir(path, 0775);
        snprintf(path, sizeof path, "%s%s/%s", game, folder, name);
        const int written = write_file(path, data, size);
        if (renderer) void_log(written ? "[game] %s named the OpenGL renderer: Direct3D again"
                                       : "[game] %s names the OpenGL renderer and cannot be written", name);
        if (language) void_log(written ? "[game] %s: speech for the country %s" : "[game] %s cannot be written for the country %s", name, country);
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
    zm_mount *zip = zm_from_env("game");
    if (language_folder(game, zip, language, sizeof language)) {
        void_files_set_base_overlay(language);
        void_log("[game] language: %s", language);
    }
    change_menus(game, zip, data);
    change_questions(game, zip, data);
    change_exit(game, zip, data, TEXTS);
    change_exit(game, zip, data, QUESTIONS);
    change_settings(game, zip, "/System", "Postal2.ini");
    change_settings(game, zip, "/Paradise Lost/System", "ParadiseLost.ini");
    zm_close(zip);
    if (result) program_init(data);                         /* program.c: which of the two games starts */
    return result;
}
