/* The main menu without its advertisement for another game and its buttons for web sites.
 *
 * MenuMain.AddSocialIcons in System/Shell.u creates them. Its first `if (!PlatformIsWindows())` (JumpIfNot, 07) becomes a
 * jump (06) to the function's end. The player's file stays as it is: a changed copy goes into the
 * overlay (userdata/Overlay), which the host reads in place of the game's own files. */
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SCRIPT "/System/Shell.u"
#define PLACE 0x10863Bu
static const uint8_t before[13] = {0x07, 0x0D, 0x00, 0x81, 0x1C, 0xC9, 0x03, 0x16, 0x16, 0x04, 0x0B, 0x07, 0x3D};
static const uint8_t after[3] = {0x06, 0xA2, 0x06};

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

static void menu_without_ads(const char *game, const char *userdata)
{
    char from[1024], folder[1024], to[1100], part[1110];
    snprintf(from, sizeof from, "%s" SCRIPT, game);
    snprintf(folder, sizeof folder, "%s/Overlay/System", userdata);
    snprintf(to, sizeof to, "%s/Overlay" SCRIPT, userdata);
    snprintf(part, sizeof part, "%s.part", to);
    size_t size = 0, old_size = 0;
    uint8_t *data = whole_file(from, &size), *old = NULL;
    if (!data || size < PLACE + sizeof before || memcmp(data + PLACE, before, sizeof before)) {
        void_log("[game] Shell.u is %s: the main menu keeps its advertisement", data ? "another version" : "not readable");
        unlink(to);                                         /* a copy of an earlier version must not stand in for this one */
        free(data);
        return;
    }
    memcpy(data + PLACE, after, sizeof after);
    old = whole_file(to, &old_size);
    if (!old || old_size != size || memcmp(old, data, size)) {
        char overlay[1024];
        snprintf(overlay, sizeof overlay, "%s/Overlay", userdata);
        mkdir(overlay, 0775);
        mkdir(folder, 0775);
        FILE *f = fopen(part, "wb");
        int good = f && fwrite(data, 1, size, f) == size;
        if (f && fclose(f)) good = 0;
        if (!good || rename(part, to)) { unlink(part); void_log("[game] could not write %s: the main menu keeps its advertisement", to); }
    }
    free(old);
    free(data);
}

/* The folders come from the host's own start: the copy has to be there before the game opens the file. */
extern int __real_void_files_init(const char *game, const char *data);
int __wrap_void_files_init(const char *game, const char *data);
int __wrap_void_files_init(const char *game, const char *data)
{
    menu_without_ads(game, data);
    return __real_void_files_init(game, data);
}
