/* android/game/stat_saves.c with a made-up script and object (test_stat_saves.py builds and runs it).
 * usage: stat_saves [original] */
#include "core_state.inc"            /* the register file, cut from the host's core.c */
#include "../../android/game/stat_saves.c"
#include <stdarg.h>

static int bad, checks;
#define CHECK(yes) do { ++checks; if (!(yes)) { ++bad; printf("line %d: %s\n", __LINE__, #yes); } } while (0)

static void fail(const char *format, ...)
{
    va_list list; va_start(list, format); vfprintf(stderr, format, list); va_end(list);
    fputc('\n', stderr); exit(2);
}
void void_lift_trap(uint32_t address, const char *what) { fail("trap at %08X: %s", address, what); }
void void_fatal(const char *format, ...) { fail("fatal: %s", format); }
void void_log(const char *format, ...) { (void)format; }
uint64_t void_perf_now_ns(void) { return 0; }
uint64_t void_counter_hz = 1;
uint64_t void_counter_frequency(void) { return 1; }

/* ---- the host and the engine around it */
static uint64_t background;
static int state = PORT_STATE_GAMEPLAY;
uint64_t void_audio_pause_state(void) { return background; }
int port_game_state(void) { return state; }

static int written;
static uint32_t written_object;
static void save_config(uint32_t object, uint32_t flags, uint32_t file)
{
    ++written; written_object = object;
    if (flags != 0x4000u || file) fail("SaveConfig(%X, %X)", flags, file);
}
/* The lifted execSaveConfig calls this one. */
void sub_98075740(void) { save_config(g_ecx, MEM32(g_esp + 4), MEM32(g_esp + 8)); g_eax = g_ecx = g_edx = 0xDDDDDDDDu; g_esp += 12; }
uint32_t void_call_guest_this(uint32_t va, uint32_t object, int count, const uint32_t *arguments)
{
    if (va != SAVE_CONFIG || count != 2) fail("call of %08X", va);
    save_config(object, arguments[0], arguments[1]);
    g_eax = g_ecx = g_edx = 0xDDDDDDDDu;
    return g_eax;
}
recomp_func_t void_resolve(uint32_t va) { fail("no function at %08X", va); return NULL; }
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) { (void)site; return void_resolve(va); }

static int ran, written_before;
static uint32_t ran_ecx;
#define ENGINE(name, bytes) void name(void) { ++ran; written_before = written; ran_ecx = g_ecx; g_esp += 4u + (bytes); }
ENGINE(sub_983EE5F0, 4)
ENGINE(sub_983E66C0, 20)
ENGINE(sub_983ED790, 4)
/* The lifted appRequestExit is in another object. */
ENGINE(sub_980888C0, 0)

#define STACK 0x18000000u
#define NAMES 0x20000000u
#define OBJECTS_AT 0x20001000u
#define FRAME 0x20002000u
#define SCRIPT 0x20003000u
enum { MANAGER = 0x20010000, OTHER = 0x20011000, CLASS_OF = 0x20012000, INT = 0x20013000, FLOAT = 0x20014000, UNLOCK = 0x20015000,
       ELSEWHERE = 0x20016000, FOREIGN = 0x20017000 };

static void name(uint32_t object, uint32_t number, const char *text)
{
    const uint32_t entry = 0x20020000u + 0x100u * number;
    NAME(object) = number;
    MEM32(NAMES + 4 * number) = entry;
    for (uint32_t i = 0; i <= strlen(text); ++i) MEM16(entry + 12 + 2 * i) = (uint8_t)text[i];
}

/* One SaveConfig of a script function; the script and the registers go on as they should. */
static void script(uint32_t object, uint32_t function, void (*f)(void))
{
    MEM32(FRAME + FRAME_NODE) = function; MEM32(FRAME + FRAME_CODE) = SCRIPT;
    MEM8(SCRIPT) = 0x16; MEM8(SCRIPT + 1) = 0x04;
    g_esp = STACK - 8; MEM32(g_esp) = FRAME; MEM32(g_esp + 4) = 0;
    g_esp -= 4; MEM32(g_esp) = RECOMP_RETADDR;
    g_ecx = object; g_ebx = 0x44444444; g_ebp = 0x55555555; g_esi = 0x66666666; g_edi = 0x77777777;
    f();
    CHECK(g_esp == STACK && MEM32(FRAME + FRAME_CODE) == SCRIPT + 1);
    CHECK(g_ebx == 0x44444444 && g_ebp == 0x55555555 && g_esi == 0x66666666 && g_edi == 0x77777777);
}
static void save(uint32_t object, uint32_t function) { script(object, function, __wrap_sub_98055620); }

static void engine(void (*f)(void), uint32_t bytes)
{
    const int before = ran;
    g_esp = STACK - bytes - 4; g_ecx = 0x12345678;
    f();
    CHECK(g_esp == STACK && ran == before + 1 && ran_ecx == 0x12345678);
}
static void tick(void) { engine(__wrap_sub_983EE5F0, 4); }

int main(int argc, char **argv)
{
    const int original = argc > 1 && !strcmp(argv[1], "original");
    if (original) setenv("POSTAL2_STAT_SAVES", "original", 1);
    if (mmap((void *)VOID_GUEST_BASE, VOID_GUEST_SPAN, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED,
             -1, 0) != (void *)VOID_GUEST_BASE) fail("no guest memory");
    g_fs_base = 0x18100000u;
    MEM32(FNAMES) = NAMES; MEM32(GOBJECTS) = OBJECTS_AT; MEM32(GOBJECTS + 4) = 10;
    name(CLASS_OF, 1, "AchievementManager"); name(INT, 2, "UpdateStatInt"); name(FLOAT, 3, "UpdateStatFloat");
    name(UNLOCK, 4, "EvaluateAchievement"); name(ELSEWHERE, 5, "P2Player");
    OWNER(INT) = OWNER(FLOAT) = OWNER(UNLOCK) = CLASS_OF;
    name(FOREIGN, 2, "UpdateStatInt"); OWNER(FOREIGN) = ELSEWHERE;      /* the same name in another class */
    INDEX(MANAGER) = 7; CLASS(MANAGER) = CLASS_OF; MEM32(OBJECTS_AT + 4 * 7) = MANAGER;
    INDEX(OTHER) = 8; CLASS(OTHER) = ELSEWHERE; MEM32(OBJECTS_AT + 4 * 8) = OTHER;

    script(MANAGER, INT, __real_sub_98055620);                          /* the lifted one, to compare with */
    CHECK(written == 1 && written_object == MANAGER);
    written = 0;

    if (original) {
        save(MANAGER, INT); save(MANAGER, FLOAT); CHECK(written == 2);
        state = PORT_STATE_MENU; tick(); CHECK(written == 2);
    } else {
        /* counts wait during play, and one writing takes them all */
        save(MANAGER, INT); save(MANAGER, FLOAT); save(MANAGER, INT); tick(); tick(); CHECK(written == 0);
        state = PORT_STATE_MENU; tick(); CHECK(written == 1 && written_object == MANAGER && written_before == 1);
        tick(); CHECK(written == 1);
        state = PORT_STATE_UNKNOWN; save(MANAGER, INT); tick(); CHECK(written == 2);
        state = PORT_STATE_GAMEPLAY;
        /* the background, another level, a save, the end: each before the engine goes on */
        save(MANAGER, INT); background = 3; tick(); CHECK(written == 3 && written_before == 3); background = 2;
        save(MANAGER, INT); engine(__wrap_sub_983E66C0, 20); CHECK(written == 4 && written_before == 4);
        save(MANAGER, INT); engine(__wrap_sub_983ED790, 4); CHECK(written == 5 && written_before == 5);
        g_esp = STACK - 4; save(MANAGER, INT); g_ecx = 0x12345678; engine(__wrap_sub_980888C0, 0); CHECK(written == 6 && written_before == 6);
        /* everything else is written at once; an unlocked achievement takes the counts along */
        save(MANAGER, INT); save(MANAGER, UNLOCK); CHECK(written == 7);
        state = PORT_STATE_MENU; tick(); CHECK(written == 7); state = PORT_STATE_GAMEPLAY;
        save(OTHER, FOREIGN); CHECK(written == 8 && written_object == OTHER);
        /* another object's save leaves the counts waiting */
        save(MANAGER, INT); save(OTHER, UNLOCK); CHECK(written == 9 && written_object == OTHER);
        engine(__wrap_sub_983ED790, 4); CHECK(written == 10 && written_object == MANAGER);
        /* an object that is gone is not touched */
        save(MANAGER, INT); MEM32(OBJECTS_AT + 4 * 7) = 0; engine(__wrap_sub_983E66C0, 20); CHECK(written == 10);
        engine(__wrap_sub_983E66C0, 20); CHECK(written == 10);
    }
    printf("%s: %d checks, %d wrong\n", original ? "as the game does" : "counts wait", checks, bad);
    return bad != 0;
}
