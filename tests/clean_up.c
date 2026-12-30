/* android/game/clean_up.c against the lifted originals on made-up classes (test_clean_up.py builds and runs it).
 * usage: clean_up FOLDER_WITH_IMAGE ROUNDS */
#include "core_state.inc"            /* the register file, cut from the host's core.c */
#include "core_image.inc"            /* where Core.dll and its classes' tables lie */
#include "../../android/game/clean_up.c"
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
void recomp_eh_push(recomp_ehframe_t *frame) { (void)frame; }
void recomp_eh_pop(recomp_ehframe_t *frame) { (void)frame; }
void sub_98063010(void) { fail("the original's own check failed: line %u", MEM32(g_esp + 12)); }

static uint64_t seed = 88172645463325252u;
static uint32_t any(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (uint32_t)(seed >> 16); }

/* ---- functions that are not Core's, and what was called */
enum { MODIFIED = 0x30000000, ODD_KILL = 0x30000010, ODD_PROPERTY = 0x30000020, ODD_STRUCT = 0x30000030, JUMP = 0x30001000, IMPORT = 0x30002000 };
static uint32_t calls[1 << 16], call_count;
static void note(uint32_t what, uint32_t a, uint32_t b)
{
    if (call_count + 3 > sizeof calls / sizeof *calls) fail("too many calls");
    calls[call_count++] = what; calls[call_count++] = a; calls[call_count++] = b;
}
static void modified(void) { note(1, g_ecx, 0); g_eax = g_ecx = g_edx = 0xDDDDDDDD; g_esp += 4; }
static void odd_kill(void) { g_eax = MEM32(g_ecx + 0x40) & 1; g_ecx = g_edx = 0xDDDDDDDD; g_esp += 4; }
static void odd_property(void) { note(2, g_ecx, MEM32(g_esp + 4)); g_eax = g_ecx = g_edx = 0xDDDDDDDD; g_esp += 8; }
static void odd_struct(void) { note(3, g_ecx, MEM32(g_esp + 4)); g_eax = g_ecx = g_edx = 0xDDDDDDDD; g_esp += 8; }

#define DECLARE(a) void sub_##a(void);
LIFTED(DECLARE)
static int by_hand;
recomp_func_t void_resolve(uint32_t va)
{
    for (;;) {
        if (MEM8(va) == 0xE9) va += 5u + MEM32(va + 1u);
        else if (MEM8(va) == 0xFF && MEM8(va + 1u) == 0x25) va = MEM32(MEM32(va + 2u));
        else break;
    }
    switch (va) {
#define CASE(a) case 0x##a: return sub_##a;
    LIFTED(CASE)
    case STRUCT: return by_hand ? __wrap_sub_9803FF20 : __real_sub_9803FF20;
    case MODIFIED: return modified;
    case ODD_KILL: return odd_kill;
    case ODD_PROPERTY: return odd_property;
    case ODD_STRUCT: return odd_struct;
    }
    fail("no function at %08X", va);
    return NULL;
}
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) { (void)site; return void_resolve(va); }
uint32_t void_call_guest_this(uint32_t va, uint32_t object, int count, const uint32_t *arguments)
{
    const uint32_t esp = g_esp;
    g_ecx = object;
    for (int i = count; i > 0; --i) { g_esp -= 4; MEM32(g_esp) = arguments[i - 1]; }
    g_esp -= 4; MEM32(g_esp) = RECOMP_RETADDR;
    void_resolve(va)();
    if (g_esp != esp) fail("stack after %08X", va);
    return g_eax;
}

/* ---- a made-up level: everything from ARENA on is compared */
#define STACK 0x18000000u
#define ARENA 0x20000000u
#define ARENA_SIZE 0x80000u
#define TABLES 0x28000000u
#define OBJECT_COUNT 64u
#define STRUCTS 6u
static uint32_t top, lists, references, dead;
static uint32_t take(uint32_t bytes) { const uint32_t at = top; top += (bytes + 7) & ~7u; if (top > ARENA + ARENA_SIZE) fail("arena full"); return at; }

static uint32_t objects_at, structs[STRUCTS], struct_size[STRUCTS];

static uint32_t reference(void)
{
    if (any() % 4 == 0) return 0;
    const uint32_t object = MEM32(objects_at + 4 * (any() % OBJECT_COUNT));
    ++references; dead += MEM32(object) == TABLES + 0x100 ? MEM32(object + ACTOR_BITS) >> 4 & 1 : 0;
    return object;
}

/* A property for something inside structure `level`; its size is in BYTES. */
static uint32_t new_property(uint32_t level, int inside)
{
    const uint32_t p = take(0x80), kind = any() % 10;
    MEM32(p + ALIKE) = inside || any() % 3 ? 1 : 1 + any() % 4;
    if (kind < 3) { MEM32(p) = TABLE_UObjectProperty; MEM32(p + BYTES) = 4; }
    else if (kind == 3) { MEM32(p) = TABLE_UDelegateProperty; MEM32(p + BYTES) = 8; }
    else if (kind == 4) { MEM32(p) = TABLE_UIntProperty; MEM32(p + BYTES) = 4; }
    else if (kind == 5) { MEM32(p) = TABLES + 0x300; MEM32(p + BYTES) = 4; }
    else if (kind < 8 && level + 1 < STRUCTS) {
        const uint32_t s = level + 1 + any() % (STRUCTS - level - 1);
        MEM32(p) = TABLE_UStructProperty; MEM32(p + INSIDE) = structs[s]; MEM32(p + BYTES) = struct_size[s];
    } else if (kind == 8 && !inside) {
        const uint32_t q = new_property(level, 1);
        MEM32(p) = TABLE_UFixedArrayProperty; MEM32(p + INSIDE) = q; MEM32(p + ALIKE) = 1;
        MEM32(p + FIXED_COUNT) = 1 + any() % 3; MEM32(p + BYTES) = MEM32(q + BYTES);
    } else if (!inside) {
        MEM32(p) = TABLE_UArrayProperty; MEM32(p + INSIDE) = new_property(level, 1); MEM32(p + BYTES) = 12;
    } else { MEM32(p) = TABLE_UObjectProperty; MEM32(p + BYTES) = 4; }
    return p;
}
static uint32_t whole(uint32_t p) { return MEM32(p + BYTES) * (MEM32(p) == TABLE_UFixedArrayProperty ? MEM32(p + FIXED_COUNT) : MEM32(p + ALIKE)); }

static void fill_struct(uint32_t structure, uint32_t data);
static void fill(uint32_t p, uint32_t data, uint32_t count)
{
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t at = data + MEM32(p + BYTES) * i, kind = MEM32(p);
        if (kind == TABLE_UObjectProperty) MEM32(at) = reference();
        else if (kind == TABLE_UDelegateProperty) { MEM32(at) = reference(); MEM32(at + 4) = any(); }
        else if (kind == TABLE_UStructProperty) fill_struct(MEM32(p + INSIDE), at);
        else if (kind == TABLE_UArrayProperty) {
            const uint32_t inside = MEM32(p + INSIDE), n = any() % 5;
            MEM32(at + 4) = n; MEM32(at + 8) = n; ++lists;
            if (n) { MEM32(at) = take(n * whole(inside)); for (uint32_t k = 0; k < n; ++k) fill(inside, MEM32(at) + k * whole(inside), 1); }
        } else MEM32(at) = any();
    }
}
static void fill_struct(uint32_t structure, uint32_t data)
{
    for (uint32_t p = MEM32(structure + FIRST_REFERENCE); p; p = MEM32(p + NEXT_REFERENCE)) {
        if (MEM32(p) == TABLE_UFixedArrayProperty) fill(MEM32(p + INSIDE), data + MEM32(p + PLACE), MEM32(p + FIXED_COUNT));
        else fill(p, data + MEM32(p + PLACE), MEM32(p + ALIKE));
    }
}

static uint32_t new_level(void)
{
    memset(GPTR(ARENA), 0, ARENA_SIZE);
    top = ARENA + 16;
    objects_at = take(4 * OBJECT_COUNT);
    MEM32(GOBJECTS) = objects_at; MEM32(GOBJECTS + 4) = OBJECT_COUNT;
    for (uint32_t i = 0; i < OBJECT_COUNT; ++i) {
        const uint32_t o = take(0x48), kind = any() % 8;
        MEM32(o) = TABLES + (kind < 3 ? 0 : kind < 7 ? 0x100 : 0x200);              /* a plain object, an actor, an unknown class */
        INDEX(o) = i; MEM32(o + ACTOR_BITS) = any() & 0xFFFFFFEFu; MEM32(o + 0x40) = any() % 4 == 0;
        if (any() % 4 == 0) MEM32(o + ACTOR_BITS) |= ACTOR_REMOVED;
        MEM32(objects_at + 4 * i) = o;
    }
    for (uint32_t s = STRUCTS; s-- > 0;) {
        const uint32_t structure = structs[s] = take(0x80);
        MEM32(structure) = s == 0 || any() % 8 ? TABLE_UStruct : TABLES + 0x400;
        uint32_t link = structure + FIRST_REFERENCE, size = 4 * (any() % 4);
        for (uint32_t n = any() % 5 + (s == 0); n; --n) {
            const uint32_t p = new_property(s, 0);
            MEM32(p + PLACE) = size; size += whole(p) + 4 * (any() % 2);
            MEM32(link) = p; link = p + NEXT_REFERENCE;
        }
        struct_size[s] = size ? size : 4;
    }
    const uint32_t data = take(struct_size[0]);
    fill_struct(structs[0], data);
    return data;
}

static void clean(uint32_t data)
{
    call_count = 0;
    g_esp = STACK - 8; MEM32(g_esp + 4) = data; MEM32(g_esp) = RECOMP_RETADDR;
    g_ecx = structs[0]; g_ebx = 0x44444444; g_ebp = 0x55555555; g_esi = 0x66666666; g_edi = 0x77777777;
    void_resolve(STRUCT)();
    if (g_esp != STACK || g_ebx != 0x44444444 || g_ebp != 0x55555555 || g_esi != 0x66666666 || g_edi != 0x77777777) fail("registers");
}

int main(int argc, char **argv)
{
    setenv("POSTAL2_CLEAN_UP", "hand", 1);
    if (argc != 3) return 1;
    if (mmap((void *)VOID_GUEST_BASE, VOID_GUEST_SPAN, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED,
             -1, 0) != (void *)VOID_GUEST_BASE) fail("no guest memory");
    char path[1024]; snprintf(path, sizeof path, "%s/Core.dll", argv[1]);
    FILE *f = fopen(path, "rb"); if (!f || !fread(GPTR(CORE_BASE), 1, CORE_SIZE, f)) fail("cannot read %s", path);
    fclose(f);
    g_fs_base = 0x18100000u;
    /* An actor's table reaches Engine's function through an import, as FPSGame.dll's do. */
    MEM8(JUMP) = 0xFF; MEM8(JUMP + 1) = 0x25; MEM32(JUMP + 2) = IMPORT; MEM32(IMPORT) = ACTOR;
    MEM32(TABLES + IS_PENDING_KILL) = NEVER_REMOVED; MEM32(TABLES + 0x100 + IS_PENDING_KILL) = JUMP; MEM32(TABLES + 0x200 + IS_PENDING_KILL) = ODD_KILL;
    for (int i = 0; i < 3; ++i) MEM32(TABLES + 0x100 * i + MODIFY) = MODIFIED;
    MEM32(TABLES + 0x300 + PROPERTY_CLEAN_UP) = ODD_PROPERTY;
    MEM32(TABLES + 0x400 + STRUCT_CLEAN_UP) = ODD_STRUCT;

    static uint8_t before[ARENA_SIZE], after[ARENA_SIZE];
    static uint32_t their_calls[sizeof calls / sizeof *calls];
    uint32_t wrong = 0, changed = 0, all_calls = 0;
    const uint32_t rounds = (uint32_t)strtoul(argv[2], NULL, 0);
    for (uint32_t round = 0; round < rounds; ++round) {
        const uint32_t data = new_level(), size = top - ARENA;
        memcpy(before, GPTR(ARENA), size);
        by_hand = 0; clean(data);
        memcpy(after, GPTR(ARENA), size); memcpy(their_calls, calls, 4 * call_count);
        const uint32_t count = call_count;
        memcpy(GPTR(ARENA), before, size);
        by_hand = 1; clean(data);
        if (count != call_count || memcmp(their_calls, calls, 4 * count) || memcmp(after, GPTR(ARENA), size)) {
            if (!wrong++) printf("round %u: %u and %u calls\n", round, count / 3, call_count / 3);
        }
        changed += memcmp(before, after, size) != 0; all_calls += count / 3;
    }
    printf("clean-up: %u levels compared, %u different; %u of them changed; %u references (%u to removed actors), %u lists, %u calls in the same order\n",
           rounds, wrong, changed, references, dead, lists, all_calls);
    return wrong != 0;
}
