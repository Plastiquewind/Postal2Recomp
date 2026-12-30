/* android/game/view_tests.c against the lifted originals on random numbers (test_view_tests.py builds and runs it).
 * usage: view_tests FOLDER_WITH_IMAGES ROUNDS */
#include "core_state.inc"            /* the register file, cut from the host's core.c */
#include "images.inc"                /* images[]: the modules as they lie in memory */
#include "../../android/game/view_tests.c"
#include <stdarg.h>

static void fail(const char *format, ...)
{
    va_list list; va_start(list, format); vfprintf(stderr, format, list); va_end(list);
    fputc('\n', stderr); exit(2);
}
void void_lift_trap(uint32_t address, const char *what) { fail("trap at %08X: %s", address, what); }
void void_fatal(const char *format, ...) { fail("fatal: %s", format); }
void void_log(const char *format, ...) { (void)format; }
uint64_t void_counter_hz = 1;
uint64_t void_counter_frequency(void) { return 1; }

static uint64_t seed = 88172645463325252u;
static uint32_t any(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (uint32_t)(seed >> 16); }
/* Mostly numbers of a level's size; some equal ones, zeros, tiny, huge, infinite and NaN */
static float number(int odd)
{
    const uint32_t kind = any() % 64;
    if (kind < 3) return kind == 1 ? -0.0f : 0.0f;
    if (kind < 8) return (float)((int)(any() % 9) - 4);
    if (odd && kind < 12) { const uint32_t bits = any(); float f; memcpy(&f, &bits, 4); return f; }
    if (odd && kind == 12) return any() & 1 ? INFINITY : -INFINITY;
    if (odd && kind == 13) return NAN;
    return ((float)(any() % 2000001) - 1000000.0f) * (kind & 1 ? 1e-6f : 0.01f);
}

void sub_98032990(void);             /* FPlane::PlaneDot */
void sub_98B8A400(void);
static void is_a(void)               /* UObject::IsA(class): some fixed answer for each pair */
{
    g_eax = ((g_ecx ^ ARG(0)) * 0x9E3779B1u >> 29) == 0;
    g_esp += 8u;
}
#define IS_A 0x10000000u
recomp_func_t void_resolve(uint32_t va)
{
    if (va == 0x98032990u) return sub_98032990;
    if (va == DOES_NOTHING) return sub_98B8A400;
    if (va == IS_A) return is_a;
    fail("no function at %08X", va);
    return NULL;
}
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) { (void)site; return void_resolve(va); }

#define STACK 0x18000000u
#define THIS 0x20000000u
#define OTHER 0x20010000u
#define SIZE 0x1000u
typedef struct { uint32_t eax, ebx, ebp, esi, edi, esp; uint8_t memory[2 * SIZE]; } outcome;
static uint32_t arguments[20];
static void call(void (*f)(void), uint32_t this, int count, const uint8_t *before, outcome *o)
{
    memcpy(GPTR(THIS), before, SIZE); memcpy(GPTR(OTHER), before + SIZE, SIZE);
    g_esp = STACK - 4u * (uint32_t)count;
    memcpy(GPTR(g_esp), arguments, 4u * (size_t)count);
    g_esp -= 4u; MEM32(g_esp) = RECOMP_RETADDR;
    g_eax = 0x11111111; g_ecx = this; g_edx = 0x33333333; g_ebx = 0x44444444; g_ebp = 0x55555555; g_esi = 0x66666666; g_edi = 0x77777777;
    f();
    *o = (outcome){g_eax, g_ebx, g_ebp, g_esi, g_edi, g_esp, {0}};
    memcpy(o->memory, GPTR(THIS), SIZE); memcpy(o->memory + SIZE, GPTR(OTHER), SIZE);
}

/* As numbers: two NaN are the same. */
static int same_memory(const outcome *a, const outcome *b, uint32_t *nans)
{
    if (!memcmp(a->memory, b->memory, sizeof a->memory)) return 1;
    for (size_t i = 0; i < sizeof a->memory; i += 4) {
        float x, y; memcpy(&x, a->memory + i, 4); memcpy(&y, b->memory + i, 4);
        if (!memcmp(&x, &y, 4)) continue;
        if (!(isnan(x) && isnan(y))) return 0;
        ++*nans;
    }
    return 1;
}

typedef struct { const char *name; void (*original)(void), (*by_hand)(void); int count; uint32_t eax; } test;
#define TEST(label, function, count, eax) {label, __real_##function, __wrap_##function, count, eax}
int main(int argc, char **argv)
{
    if (argc != 3) return 1;
    if (mmap((void *)VOID_GUEST_BASE, VOID_GUEST_SPAN, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED,
             -1, 0) != (void *)VOID_GUEST_BASE) fail("no guest memory");
    for (unsigned i = 0; i < sizeof images / sizeof *images; ++i) {
        char path[1024]; snprintf(path, sizeof path, "%s/%s", argv[1], images[i].file);
        FILE *f = fopen(path, "rb"); if (!f || !fread(GPTR(images[i].base), 1, images[i].size, f)) fail("cannot read %s", path);
        fclose(f);
    }
    MEM32(0x9886B32Cu) = 0x98032990u;       /* Engine's imports that these functions use */
    MEM32(0x9886B144u) = IS_A;
    MEM32(IS_EDITOR) = 0x21000000u;
    MEM32(0x98B8E18Cu) = 0x21000010u;       /* D3DDrv's import: which kinds of processor to copy for */
    g_fs_base = 0x18100000u;
    static const test tests[] = {
        TEST("box", sub_984705D0, 6, 0xFF), TEST("ball", sub_98474500, 4, 0xFF), TEST("hidden", sub_9845BD30, 1, ~0u),
        TEST("matrix *", sub_980201A0, 17, ~0u), TEST("matrix *=", sub_98023C80, 16, 0), TEST("array", sub_98B73510, 4, 0),
        TEST("copy", sub_98B735F0, 3, 0),
    };
    int bad = 0;
    for (unsigned t = 0; t < sizeof tests / sizeof *tests; ++t) {
        uint32_t wrong = 0, nans = 0, answers[4] = {0}, odd_ones = 0;
        const uint32_t rounds = (uint32_t)strtoul(argv[2], NULL, 0);
        for (uint32_t round = 0; round < rounds; ++round) {
            static uint8_t before[2 * SIZE];
            static outcome a, b;
            const int odd = round % 4 == 3;
            uint32_t this = THIS;
            odd_ones += odd;
            for (size_t i = 0; i < sizeof before; i += 4) { const float f = number(odd); memcpy(before + i, &f, 4); }
            for (int i = 0; i < 20; ++i) { const float f = number(odd); memcpy(&arguments[i], &f, 4); }
            if (t < 2) {
                const uint32_t planes = any() % 33;
                memcpy(before + PLANE_COUNT, &planes, 4);
                for (uint32_t i = 0; i < planes * 4 && round % 2; ++i) if (i % 4 == 3) {    /* far planes, so that some are inside */
                    float far = fabsf(number(0)) * 100.0f; memcpy(before + 4 * i, &far, 4);
                }
                if (t == 0) for (int i = 3; i < 6; ++i) arguments[i] &= 0x7FFFFFFFu;
                if (t == 1) arguments[3] &= 0x7FFFFFFFu;
            } else if (t == 2) {                /* hidden objects only: all others go to the original */
                for (size_t i = 0; i < sizeof before; i += 4) { const uint32_t bits = any(); memcpy(before + i, &bits, 4); }
                before[ACTOR_FLAGS] |= ACTOR_HIDDEN; before[ACTOR_ALWAYS] &= (uint8_t)~ALWAYS;
                before[0x3F] = any() & 1 ? 0xB : any() & 1 ? 8 : 0;
                for (int i = 0; i < 2; ++i) if (any() & 1) memset(before + (i ? 0x150 : 0x158), 0, 4);
                const uint32_t viewport = OTHER + 0x400, settings = OTHER + 0x800;
                memcpy(before + SIZE + 4, &viewport, 4); memcpy(before + SIZE + 0x400 + 0x30, &settings, 4);
                arguments[0] = THIS; this = OTHER;
            } else if (t == 3) {
                arguments[0] = any() % 4 ? OTHER : THIS;                                   /* also over the first factor */
            } else if (t == 5) {
                arguments[0] = OTHER; arguments[1] = 4 * (any() % 5); arguments[2] = any() % 200; arguments[3] = DOES_NOTHING;
            } else if (t == 6) {
                arguments[0] = (any() & 1 ? OTHER : THIS) + any() % 1024; arguments[1] = THIS + any() % 1024; arguments[2] = any() % 3 ? any() % 64 : any() % 2048;
            }
            call(tests[t].original, this, tests[t].count, before, &a);
            call(tests[t].by_hand, this, tests[t].count, before, &b);
            const int same = !((a.eax ^ b.eax) & tests[t].eax) && a.ebx == b.ebx && a.ebp == b.ebp && a.esi == b.esi && a.edi == b.edi &&
                             a.esp == b.esp && same_memory(&a, &b, &nans);
            if (!same && !wrong++) printf("%s: round %u: eax %08X and %08X, esp %08X and %08X\n", tests[t].name, round, a.eax, b.eax, a.esp, b.esp);
            ++answers[a.eax & 3];
        }
        printf("%s: %u compared (%u with odd numbers), %u different, %u NaN of another kind", tests[t].name, rounds, odd_ones, wrong, nans);
        if (t < 2) printf("; answers %u %u %u %u", answers[0], answers[1], answers[2], answers[3]);
        printf("\n");
        bad |= wrong != 0;
    }
    return bad;
}
