/* The game keeps the counts of its achievements (kills and the like) in the settings, and its script writes all of them
 * after every single one: AchievementManager.UpdateStatInt and UpdateStatFloat end in SaveConfig, which takes 17 to 19 ms on
 * a Retroid Pocket 5, two or three times for one kill in the middle of a fight. The counts themselves are in the script's object
 * at once. Only their writing waits here, for the next menu, map or film, another level, a saved game, the background or the
 * end. Whatever else the script saves, an unlocked achievement above all, is written at once and takes the counts along.
 * What a crash or a killed app loses is the counts since the last writing.
 *
 * POSTAL2_STAT_SAVES=original in userdata/env.txt writes every time, as the game does. tests/test_stat_saves.py. */
#include "objects.h"
#include <stdlib.h>
#include <string.h>

#define SAVE_CONFIG 0x98075740u             /* UObject::SaveConfig(flags, file) */
#define CPF_CONFIG 0x4000u
#define FRAME_NODE 4u                       /* FFrame: the function that runs, */
#define FRAME_CODE 0xCu                     /* and where it is */
#define DEBUG_INFO 0x42u                    /* a mark for the script debugger, which the original steps over */

#define WRAPPED(name) extern void __real_##name(void); void __wrap_##name(void); void __wrap_##name(void)

extern uint64_t void_audio_pause_state(void);

/* The script's object whose counts are not written yet, its place in the engine's list and its class; how many changes */
static uint32_t waiting, waiting_index, waiting_class, counts;

static int as_the_game_does(void)
{
    static int known = -1;
    if (known < 0) {
        const char *text = getenv("POSTAL2_STAT_SAVES");
        known = text && !strcmp(text, "original");
        if (known) void_log("[game] counts of achievements: written every time");
    }
    return known;
}

static int still_there(void)
{
    return waiting_index < MEM32(GOBJECTS + 4) && MEM32(MEM32(GOBJECTS) + 4 * waiting_index) == waiting &&
           CLASS(waiting) == waiting_class;
}

static void write_counts(const char *when)
{
    if (!waiting) return;
    const uint32_t object = waiting, count = counts, ecx = g_ecx, edx = g_edx, eax = g_eax;
    const int there = still_there();
    const uint64_t start = void_perf_now_ns();
    waiting = counts = 0;
    if (there) void_call_guest_this(SAVE_CONFIG, object, 2, (const uint32_t[]){CPF_CONFIG, 0});
    g_ecx = ecx; g_edx = edx; g_eax = eax;
    void_log("[game] counts of achievements: %u changes %s %s, %.1f ms", count, there ? "written" : "LOST", when,
             (double)(void_perf_now_ns() - start) / 1e6);
}

/* Whether the script that calls is one of the two that count. */
static int counting(uint32_t frame)
{
    const uint32_t function = MEM32(frame + FRAME_NODE);
    char name[64];
    if (!function || !OWNER(function)) return 0;
    name_of(name, function);
    if (strcmp(name, "UpdateStatInt") && strcmp(name, "UpdateStatFloat")) return 0;
    name_of(name, OWNER(function));
    return !strcmp(name, "AchievementManager");
}

/* UObject::execSaveConfig(frame, result) */
WRAPPED(sub_98055620)
{
    const uint32_t object = g_ecx, frame = MEM32(g_esp + 4u), code = MEM32(frame + FRAME_CODE);
    if (as_the_game_does() || !counting(frame) || MEM8(code + 1u) == DEBUG_INFO) {
        if (object == waiting) waiting = counts = 0;        /* this one writes the counts as well */
        __real_sub_98055620();
        return;
    }
    if (waiting && waiting != object) write_counts("for another object");
    waiting = object;
    waiting_index = INDEX(object);
    waiting_class = CLASS(object);
    ++counts;
    MEM32(frame + FRAME_CODE) = code + 1u;                  /* past the end of the call's arguments */
    g_esp += 4u + 8u;
}

/* UGameEngine::Tick(seconds), once a frame */
WRAPPED(sub_983EE5F0)
{
    if (__builtin_expect(waiting != 0, 0)) {
        if (void_audio_pause_state() & 1u) write_counts("in the background");
        else if (port_game_state() != PORT_STATE_GAMEPLAY) write_counts("outside of play");
    }
    __real_sub_983EE5F0();
}

/* UGameEngine::LoadMap */
WRAPPED(sub_983E66C0) { write_counts("before a level"); __real_sub_983E66C0(); }

/* UGameEngine::SaveGame(slot) */
WRAPPED(sub_983ED790) { write_counts("before a save"); __real_sub_983ED790(); }

/* appRequestExit(at once) */
WRAPPED(sub_980888C0) { write_counts("before the end"); __real_sub_980888C0(); }
