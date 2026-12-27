/* The lifted ogg, vorbis, vorbisfile and msvcr120, as the APK has them, decode one of the game's music files.
 * usage: music_decoder IMAGES FILE.ogg OUT.raw BYTES     (test_music_decoder.py builds and runs it)
 * Everything from the first ov_read on is written to OUT, at most BYTES. Then ov_time_seek(0), as the game does to
 * repeat the music, and the first samples have to come again. */
#include "core_state.inc"            /* the register file, cut from the host's core.c */
#include "test_functions.inc"        /* functions[]: every lifted function of the four modules; imports[], images[] */
#include <stdarg.h>

static uint32_t top = 0x20000000u;   /* the guest's heap: only ever grows, a size in front of each block */
static FILE *music;

static void fail(const char *format, ...)
{
    va_list list; va_start(list, format); vfprintf(stderr, format, list); va_end(list);
    fputc('\n', stderr); exit(2);
}
void void_lift_trap(uint32_t address, const char *what) { fail("trap at %08X: %s", address, what); }
void void_fatal(const char *format, ...) { fail("fatal: %s", format); }
/* What only other parts of msvcr120 use: its start-up, which the test leaves out, and fmod. */
#define UNUSED(name, args) void name args { fail(#name " called"); }
UNUSED(void_cpuid, (uint32_t leaf, uint32_t subleaf))
UNUSED(void_fpu_remainder, (uint32_t address, int nearest))
UNUSED(void_fpu_clear_exceptions, (void))
UNUSED(void_cmpxchg8b, (void))
void void_log(const char *format, ...) { (void)format; }

static uint32_t take(uint32_t size)
{
    uint32_t at = top + 16;
    top = (at + size + 15u) & ~15u;
    if (top > 0x90000000u) fail("out of memory");
    MEM32(at - 4) = size;
    return at;
}
#define A(i) MEM32(g_esp + 4 + 4 * (i))
#define NATIVE(name, value) static void name(void) { uint32_t result = (value); g_eax = result; g_esp += 4; }
static uint32_t zeroed(uint32_t size) { uint32_t at = take(size); memset(GPTR(at), 0, size); return at; }
static uint32_t larger(uint32_t old, uint32_t size)
{
    if (old && MEM32(old - 4) >= size) return old;
    uint32_t at = take(size);
    if (old) memcpy(GPTR(at), GPTR(old), MEM32(old - 4));
    return at;
}
NATIVE(n_malloc, take(A(0)))
NATIVE(n_calloc, zeroed(A(0) * A(1)))
NATIVE(n_realloc, larger(A(0), A(1)))
NATIVE(n_free, 0)
static uint32_t errno_at(void) { static uint32_t at; return at ? at : (at = zeroed(4)); }
NATIVE(n_errno, errno_at())      /* the original keeps it with the thread's data, which start-up makes */
NATIVE(n_read, (uint32_t)fread(GPTR(A(0)), A(1), A(2), music))
NATIVE(n_seek, (uint32_t)fseek(music, (long)A(1), (int)A(3)))      /* the offset has 64 bits */
NATIVE(n_close, 0)
NATIVE(n_tell, (uint32_t)ftell(music))
static const struct { const char *name; recomp_func_t code; } natives[] = {
    {"malloc", n_malloc}, {"calloc", n_calloc}, {"realloc", n_realloc}, {"free", n_free}, {"_errno", n_errno},
    {"cb_read", n_read}, {"cb_seek", n_seek}, {"cb_close", n_close}, {"cb_tell", n_tell},
};
#define NATIVE_BASE 0x10000000u
static uint32_t native(const char *name)
{
    for (unsigned i = 0; i < sizeof natives / sizeof *natives; ++i) if (!strcmp(natives[i].name, name)) return NATIVE_BASE + 16 * i;
    return 0;
}

recomp_func_t void_resolve(uint32_t va)
{
    if (va - NATIVE_BASE < 16 * sizeof natives / sizeof *natives) return natives[(va - NATIVE_BASE) / 16].code;
    size_t low = 0, high = sizeof functions / sizeof *functions;
    while (low < high) {
        size_t middle = (low + high) / 2;
        if (functions[middle].va == va) return functions[middle].code;
        if (functions[middle].va < va) low = middle + 1; else high = middle;
    }
    fail("no function at %08X", va);
    return NULL;
}
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) { (void)site; return void_resolve(va); }

static uint32_t call(uint32_t va, unsigned count, const uint32_t *args)      /* cdecl */
{
    uint32_t before = g_esp;
    g_esp -= 4 * count;
    for (unsigned i = 0; i < count; ++i) MEM32(g_esp + 4 * i) = args[i];
    g_esp -= 4; MEM32(g_esp) = RECOMP_RETADDR;
    void_resolve(va)();
    if (g_esp != before - 4 * count) fail("%08X left the stack at %08X, not %08X", va, g_esp, before - 4 * count);
    g_esp = before;
    return g_eax;
}
#define CALL(va, ...) call(va, sizeof (uint32_t[]){__VA_ARGS__} / 4, (uint32_t[]){__VA_ARGS__})

int main(int argc, char **argv)
{
    if (argc != 5) return 1;
    void *window = mmap((void *)VOID_GUEST_BASE, VOID_GUEST_SPAN, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0);
    if (window != (void *)VOID_GUEST_BASE) fail("no guest memory");
    for (unsigned i = 0; i < sizeof images / sizeof *images; ++i) {          /* already laid out by the test */
        char path[1024]; snprintf(path, sizeof path, "%s/%s", argv[1], images[i].file);
        FILE *f = fopen(path, "rb"); if (!f || !fread(GPTR(images[i].base), 1, images[i].size, f)) fail("cannot read %s", path);
        fclose(f);
    }
    for (unsigned i = 0; i < sizeof imports / sizeof *imports; ++i) {
        uint32_t own = native(imports[i].name);
        MEM32(imports[i].slot) = own ? own : imports[i].target;
    }
    g_esp = 0x18000000u; g_fs_base = 0x18100000u;
    if (!(music = fopen(argv[2], "rb"))) fail("cannot open %s", argv[2]);
    FILE *out = fopen(argv[3], "wb"); if (!out) fail("cannot write %s", argv[3]);

    uint32_t vf = zeroed(4096), pcm = take(65536), section = take(4), left = (uint32_t)strtoul(argv[4], NULL, 0), first = 0;
    int error = (int)CALL(OV_OPEN_CALLBACKS, 1, vf, 0, 0, native("cb_read"), native("cb_seek"), native("cb_close"), native("cb_tell"));
    if (error) fail("ov_open_callbacks: %d", error);
    static uint8_t start[65536], again[65536];
    while (left) {
        int got = (int)CALL(OV_READ, vf, pcm, left < 65536 ? left : 65536, 0, 2, 1, section);
        if (got < 0) fail("ov_read: %d", got);
        if (!got) break;
        if (first < sizeof start) {
            uint32_t n = (uint32_t)got < sizeof start - first ? (uint32_t)got : sizeof start - first;
            memcpy(start + first, GPTR(pcm), n); first += n;
        }
        fwrite(GPTR(pcm), 1, (size_t)got, out);
        left -= (uint32_t)got;
    }
    fclose(out);
    if ((error = (int)CALL(OV_TIME_SEEK, vf, 0, 0))) fail("ov_time_seek: %d", error);
    for (uint32_t at = 0; at < first;) {
        int got = (int)CALL(OV_READ, vf, pcm, first - at, 0, 2, 1, section);
        if (got <= 0) fail("ov_read after the seek: %d", got);
        memcpy(again + at, GPTR(pcm), (size_t)got); at += (uint32_t)got;
    }
    int most = 0;
    for (uint32_t i = 0; i + 1 < first; i += 2) { int d = abs((int16_t)(start[i] | start[i + 1] << 8) - (int16_t)(again[i] | again[i + 1] << 8)); if (d > most) most = d; }
    CALL(OV_CLEAR, vf);
    printf("repeat differs by %d\n", most);
    return most > 1;
}
