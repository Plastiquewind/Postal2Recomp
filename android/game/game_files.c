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
 *
 * System/Postal2.ini: a player who turned that renderer on, here or on a PC, gets the Direct3D one back. */
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SCRIPT "/System/Shell.u"
#define SETTINGS "/System/Postal2.ini"

typedef struct {
    uint32_t place;
    const char *what;
    uint8_t length, before[15], after[15];
} change_t;
static const change_t changes[] = {
    {0x10863B, "the main menu keeps its advertisement", 13,
     {0x07, 0x0D, 0x00, 0x81, 0x1C, 0xC9, 0x03, 0x16, 0x16, 0x04, 0x0B, 0x07, 0x3D},
     {0x06, 0xA2, 0x06, 0x81, 0x1C, 0xC9, 0x03, 0x16, 0x16, 0x04, 0x0B, 0x07, 0x3D}},
    {0x0FC87F, "the Video menu keeps \"Use OpenGL Renderer\"", 15,
     {0x0F, 0x01, 0x6B, 0x0B, 0x1B, 0x0C, 0x01, 0x61, 0x2B, 0x01, 0x60, 0x2B, 0x01, 0x01, 0x16},   /* 27 bytes in memory */
     {0x06, 0xD3, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x0B, 0x0B, 0x0B, 0x0B}},  /* 3 + 4 * 5 + 4 */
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

/* A file of the game, `name` with its leading slash: from the folder, or else from the ZIP. */
static uint8_t *game_file(const char *game, const zm_mount *zip, const char *name, size_t *size)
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

static void change_menus(const char *game, const zm_mount *zip, const char *userdata)
{
    char folder[1024], to[1100];
    snprintf(to, sizeof to, "%s/Overlay" SCRIPT, userdata);
    size_t size = 0, old_size = 0;
    int made = 0;
    uint8_t *data = game_file(game, zip, SCRIPT, &size), *old = NULL;
    for (size_t i = 0; i < sizeof changes / sizeof *changes; ++i) {
        const change_t *c = &changes[i];
        if (data && size >= c->place + c->length && !memcmp(data + c->place, c->before, c->length)) {
            memcpy(data + c->place, c->after, c->length);
            ++made;
        } else void_log("[game] Shell.u is %s: %s", data ? "another version" : "not readable", c->what);
    }
    if (!made) unlink(to);                                  /* a copy of an earlier version must not stand in for this one */
    else if (!(old = whole_file(to, &old_size)) || old_size != size || memcmp(old, data, size)) {
        snprintf(folder, sizeof folder, "%s/Overlay", userdata);
        mkdir(folder, 0775);
        snprintf(folder, sizeof folder, "%s/Overlay/System", userdata);
        mkdir(folder, 0775);
        if (!write_file(to, data, size)) void_log("[game] could not write %s: the menus stay as they are", to);
    }
    free(old);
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

static void direct3d_again(const char *game, const zm_mount *zip)
{
    static const char wrong[] = "RenderDevice=OpenGLDrv.OpenGLRenderDevice", right[] = "RenderDevice=D3DDrv.D3DRenderDevice";
    size_t size = 0, found = 0;
    uint8_t *data = game_file(game, zip, SETTINGS, &size);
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
        snprintf(path, sizeof path, "%s/System", game);
        mkdir(path, 0775);                                  /* only a game in its ZIP lacks it */
        snprintf(path, sizeof path, "%s" SETTINGS, game);
        void_log(write_file(path, data, size) ? "[game] Postal2.ini named the OpenGL renderer: Direct3D again"
                                              : "[game] Postal2.ini names the OpenGL renderer and cannot be written");
    }
    free(data);
}

/* The folders come from the host's own start: the files have to be ready before the game opens them. */
extern int __real_void_files_init(const char *game, const char *data);
int __wrap_void_files_init(const char *game, const char *data);
int __wrap_void_files_init(const char *game, const char *data)
{
    const int result = __real_void_files_init(game, data);  /* makes the folder of a game in its ZIP */
    zm_mount *zip = zm_from_env("game");
    change_menus(game, zip, data);
    direct3d_again(game, zip);
    zm_close(zip);
    return result;
}
