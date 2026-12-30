/* android/game/loads.c with made-up packages and file names (test_loads.py builds and runs it). */
#include "core_state.inc"
#include "../../android/game/loads.c"
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
void void_lift_trap(uint32_t a, const char *w) { printf("trap %08X %s\n", a, w); exit(2); }
void void_fatal(const char *f, ...) { printf("%s\n", f); exit(2); }
void void_log(const char *f, ...) { (void)f; }
uint64_t void_counter_hz = 1;
uint64_t void_counter_frequency(void) { return 1; }

static int deleted, checks, wrong;
void __real_sub_98958140(void) { ++deleted; g_eax = 1; g_esp += 16; }

static void map(uint32_t a, uint32_t n)
{
    if (mmap(GPTR(a), n, 3, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) { perror("mmap"); exit(2); }
}
static void text(uint32_t at, const char *s) { do { MEM16(at) = (uint8_t)*s; at += 2; } while (*s++); }

enum { OBJECTS = 0x20010000, NAMES = 0x20020000, ENTRIES = 0x20030000, THINGS = 0x20040000, FILE_NAME = 0x20050000 };
static void object(uint32_t i, const char *name, uint32_t owner)
{
    const uint32_t o = THINGS + 0x100 * i;
    MEM32(NAMES + 4 * i) = ENTRIES + 0x100 * i;
    text(ENTRIES + 0x100 * i + 12, name);
    MEM32(o + 4) = i; MEM32(o + 0x18) = owner; MEM32(o + 0x20) = i;
    MEM32(OBJECTS + 4 * i) = o;
}
static void check(const char *file, int goes)
{
    const uint32_t esp = g_esp = 0x20FF0000;
    text(FILE_NAME, file);
    MEM32(esp + 4) = FILE_NAME;
    deleted = 0; g_eax = 77;
    __wrap_sub_98958140();
    ++checks;
    if (deleted != goes || g_eax != (uint32_t)goes || g_esp != esp + 16) { ++wrong; printf("wrong: %s\n", file); }
}

int main(void)
{
    map(0x20000000, 0x1000000); map(0x981E0000, 0x10000);
    MEM32(GOBJECTS) = OBJECTS; MEM32(GOBJECTS + 4) = 8; MEM32(FNAMES) = NAMES;
    object(1, "Engine", 0);
    object(2, "LoadMe_0", 0);
    object(3, "LoadMe_1", THINGS + 0x100);                  /* not a package */
    object(4, "LoadMe_12", 0);
    check("LoadMe_0.usa", 0);
    check("loadme_0.USA", 0);
    check("..\\System\\LoadMe_0.usa", 0);
    check("LoadMe_12.usa", 0);
    check("LoadMe_1.usa", 1);
    check("LoadMe_2.usa", 1);
    check("LoadMe_.usa", 1);
    check("LoadMe_0x.usa", 1);
    check("LoadMe_0.usa.bak", 1);
    check("LoadMe_0", 1);
    check("..\\Save\\Save0.usa", 1);
    check("..\\Save\\Save.tmp", 1);
    check("Engine.usa", 1);
    MEM32(OBJECTS + 8) = 0;                                 /* the old level is gone */
    check("LoadMe_0.usa", 1);
    printf("loads: %d checks, %d wrong\n", checks, wrong);
    return wrong != 0;
}
