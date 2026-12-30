/* Loading a second save. For every save it loads, the engine makes a working copy, System/LoadMe_0.usa, and opens that as a
 * level. The level before it stays in memory a while longer, and the engine looks up a level by its name first: with the same
 * name for the new copy it takes the old level, whatever save was chosen. It is meant to take the next free number instead
 * when it cannot delete the old copy, which Windows refuses for a file that is still open. Android deletes open files, so the
 * number was always 0. Here a working copy whose level is still in memory cannot be deleted either.
 * tests/test_loads.py. */
#include "objects.h"
#include <string.h>

extern void __real_sub_98958140(void);
void __wrap_sub_98958140(void);

/* "LoadMe_<number>" out of "[folder\]LoadMe_<number>.usa", or 0 */
static int working_copy(char out[64], uint32_t file)
{
    size_t n = 0;
    if (!file) return 0;
    for (uint32_t at = file;; at += 2) {
        const uint16_t c = MEM16(at);
        if (!c) break;
        if (c == '\\' || c == '/') { n = 0; continue; }
        if (c > 127 || n == 63) return 0;
        out[n++] = (char)c;
    }
    out[n] = 0;
    char *end = strchr(out, '.');
    if (!end || strcasecmp(end, ".usa") || strncasecmp(out, "LoadMe_", 7)) return 0;
    *end = 0;
    return out[7] && strspn(out + 7, "0123456789") == strlen(out + 7);
}

static int in_memory(const char *package)
{
    const uint32_t list = MEM32(GOBJECTS), count = MEM32(GOBJECTS + 4);
    char name[64];
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t object = MEM32(list + 4 * i);
        if (!object || OWNER(object)) continue;             /* a package belongs to nothing */
        name_of(name, object);
        if (!strcasecmp(name, package)) return 1;
    }
    return 0;
}

/* FFileManager::Delete(file, it has to be there, also if read-only) */
void __wrap_sub_98958140(void)
{
    char package[64];
    if (working_copy(package, MEM32(g_esp + 4u)) && in_memory(package)) {
        void_log("[game] %s is still in memory: the save gets the next name", package);
        g_eax = 0;
        g_esp += 4u + 12u;
        return;
    }
    __real_sub_98958140();
}
